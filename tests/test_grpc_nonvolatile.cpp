// Copyright 2027 Robert Smallshire <robert@smallshire.org.uk>
//
// This file is part of Beebium.
//
// Beebium is free software: you can redistribute it and/or modify it under the terms of the
// GNU General Public License as published by the Free Software Foundation, either version 3 of the
// License, or (at your option) any later version. Beebium is distributed in the hope that it will
// be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
// FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.
// You should have received a copy of the GNU General Public License along with Beebium.
// If not, see <https://www.gnu.org/licenses/>.

// NonvolatileService over a served machine (#332).

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "beebium/Machines.hpp"
#include "beebium/econet/TestBackend.hpp"
#include "beebium/server/NonvolatileConfigurationImpl.hpp"
#include "beebium/service/NonvolatileService.hpp"
#include "beebium/service/Server.hpp"

#include <grpcpp/grpcpp.h>

#include <map>
#include <memory>
#include <string>

using Catch::Matchers::ContainsSubstring;

namespace {

template <typename MachineType>
class Fixture {
public:
    Fixture() {
        machine_->reset();
        if constexpr (beebium::HasNonvolatileStore<typename MachineType::Memory>) {
            configuration_ =
                std::make_unique<beebium::server::NonvolatileConfigurationImpl<MachineType>>(
                    *machine_);
        }
        service_ = std::make_unique<beebium::service::NonvolatileServiceImpl>(configuration_.get());
        server_ = std::make_unique<beebium::service::Server<MachineType>>(*machine_, "127.0.0.1", 0);
        grpc::Service* services[] = {service_.get()};
        server_->start({}, {}, false, {}, nullptr, services);
        channel_ = grpc::CreateChannel("127.0.0.1:" + std::to_string(server_->port()),
                                       grpc::InsecureChannelCredentials());
        stub_ = beebium::NonvolatileService::NewStub(channel_);
    }
    ~Fixture() { server_->stop(); }

    MachineType& machine() { return *machine_; }
    std::shared_ptr<grpc::Channel> channel() { return channel_; }

    beebium::GetStoreResponse store() {
        grpc::ClientContext context;
        beebium::GetStoreResponse response;
        REQUIRE(stub_->GetStore(&context, {}, &response).ok());
        return response;
    }

    std::map<std::string, std::string> options() {
        const auto response = store();
        return {response.configuration().begin(), response.configuration().end()};
    }

    grpc::Status set_bytes(const std::map<uint32_t, uint32_t>& bytes) {
        grpc::ClientContext context;
        beebium::SetBytesRequest request;
        for (const auto& [address, value] : bytes) (*request.mutable_bytes())[address] = value;
        beebium::SetBytesResponse response;
        auto status = stub_->SetBytes(&context, request, &response);
        message = response.message();
        return status;
    }

    grpc::Status set_options(const std::map<std::string, std::string>& options) {
        grpc::ClientContext context;
        beebium::SetConfigurationRequest request;
        for (const auto& [key, value] : options) (*request.mutable_configuration())[key] = value;
        beebium::SetConfigurationResponse response;
        auto status = stub_->SetConfiguration(&context, request, &response);
        message = response.message();
        return status;
    }

    std::string message;  // the last setter's

private:
    std::unique_ptr<MachineType> machine_ = std::make_unique<MachineType>();
    std::unique_ptr<beebium::service::NonvolatileConfiguration> configuration_;
    std::unique_ptr<beebium::service::NonvolatileServiceImpl> service_;
    std::unique_ptr<beebium::service::Server<MachineType>> server_;
    std::shared_ptr<grpc::Channel> channel_;
    std::unique_ptr<beebium::NonvolatileService::Stub> stub_;
};

int byte_of(const beebium::GetStoreResponse& store, std::size_t address) {
    return static_cast<unsigned char>(store.bytes().at(address));
}

}  // namespace

TEST_CASE("NonvolatileService reads back the bytes and options it set", "[grpc][nvram]") {
    Fixture<beebium::Master128> master;
    const auto seed = master.store();
    CHECK(seed.present());
    CHECK(seed.size() == 50);
    CHECK(seed.vocabulary() == "acorn-mos-3");
    CHECK(seed.bytes().size() == 50);

    REQUIRE(master.set_bytes({{46, 0xA5}, {12, 40}}).ok());
    CHECK_THAT(master.message, ContainsSubstring("next Ctrl-Break"));
    auto store = master.store();
    CHECK(byte_of(store, 46) == 0xA5);
    CHECK(master.options().at("delay") == "40");

    REQUIRE(master.set_options({{"boot", "true"}, {"mode", "135"}, {"tv_position", "-1"}, {"tv_interlace", "true"}}).ok());
    CHECK_THAT(master.message, ContainsSubstring("next Ctrl-Break"));
    const auto options = master.options();
    CHECK(options.at("boot") == "true");
    CHECK(options.at("mode") == "135");
    CHECK(options.at("tv_position") == "-1");
    CHECK(options.at("tv_interlace") == "true");
    // Another option in the same byte as one set keeps its bits.
    const std::map<std::string, std::string> before(seed.configuration().begin(),
                                                    seed.configuration().end());
    CHECK(options.at("data") == before.at("data"));
}

TEST_CASE("every option NonvolatileService reports, it accepts back unchanged", "[grpc][nvram]") {
    auto round_trips = [](auto& fixture) {
        const auto before = fixture.store();
        REQUIRE(fixture.set_options(fixture.options()).ok());
        CHECK(fixture.store().bytes() == before.bytes());
    };
    Fixture<beebium::Master128> master;
    round_trips(master);
    Fixture<beebium::ModelBIntegraB> integra_b;
    CHECK(integra_b.store().vocabulary() == "integra-b-ibos");
    CHECK(integra_b.store().size() == 128);
    round_trips(integra_b);
}

TEST_CASE("NonvolatileService refuses what the store does not take, whole", "[grpc][nvram]") {
    Fixture<beebium::Master128> master;
    const auto before = master.store().bytes();
    auto refused = [&](const grpc::Status& status, const std::string& why) {
        CHECK(status.error_code() == grpc::StatusCode::INVALID_ARGUMENT);
        CHECK_THAT(status.error_message(), ContainsSubstring(why));
        CHECK(master.store().bytes() == before);
    };
    refused(master.set_bytes({{1, 1}, {50, 1}}), "beyond this model's non-volatile store");
    refused(master.set_bytes({{1, 1}, {2, 256}}), "from 0 to 255");
    refused(master.set_options({{"boot", "true"}, {"zoom", "1"}}), "'zoom' is not one of");
    refused(master.set_options({{"boot", "true"}, {"mode", "9"}}), "from 0 to 7");
    refused(master.set_options({{"boot", "yes"}}), "true or false");
}

TEST_CASE("NonvolatileService on a machine with no store", "[grpc][nvram]") {
    Fixture<beebium::ModelB> model_b;
    CHECK_FALSE(model_b.store().present());
    CHECK(model_b.store().size() == 0);
    CHECK(model_b.set_bytes({{1, 1}}).error_code() == grpc::StatusCode::FAILED_PRECONDITION);
    CHECK(model_b.set_options({{"boot", "true"}}).error_code() ==
          grpc::StatusCode::FAILED_PRECONDITION);
}

TEST_CASE("byte 0 set through NonvolatileService is Econet's station", "[grpc][nvram][econet]") {
    Fixture<beebium::Master128> master;
    auto& memory = master.machine().state().memory;
    memory.econet_socket.enable(1, std::make_unique<beebium::TestBackend>());

    auto econet = beebium::EconetService::NewStub(master.channel());
    auto station = [&] {
        grpc::ClientContext context;
        beebium::GetEconetStatusResponse response;
        REQUIRE(econet->GetEconetStatus(&context, {}, &response).ok());
        return response.station_id();
    };
    REQUIRE(master.set_bytes({{0, 42}}).ok());
    CHECK(station() == 42);
    REQUIRE(master.set_options({{"station", "43"}}).ok());
    CHECK(station() == 43);

    grpc::ClientContext context;
    beebium::SetStationIdRequest request;
    request.set_station_id(44);
    beebium::SetStationIdResponse response;
    REQUIRE(econet->SetStationId(&context, request, &response).ok());
    CHECK(byte_of(master.store(), 0) == 44);
}
