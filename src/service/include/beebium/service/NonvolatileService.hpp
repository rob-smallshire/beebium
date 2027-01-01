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

#ifndef BEEBIUM_SERVICE_NONVOLATILE_SERVICE_HPP
#define BEEBIUM_SERVICE_NONVOLATILE_SERVICE_HPP

#include "nvram.grpc.pb.h"

#include "beebium/service/NonvolatileConfiguration.hpp"

#include <grpcpp/grpcpp.h>

#include <map>
#include <string>

namespace beebium::service {

// NonvolatileService over one machine's store, or over none (nullptr).
class NonvolatileServiceImpl final : public beebium::NonvolatileService::Service {
public:
    explicit NonvolatileServiceImpl(NonvolatileConfiguration* configuration)
        : configuration_(configuration) {}

    NonvolatileServiceImpl(const NonvolatileServiceImpl&) = delete;
    NonvolatileServiceImpl& operator=(const NonvolatileServiceImpl&) = delete;

    grpc::Status GetStore(grpc::ServerContext*, const GetStoreRequest*,
                          GetStoreResponse* response) override {
        if (!configuration_) return grpc::Status::OK;
        const auto store = configuration_->store();
        response->set_present(true);
        response->set_size(static_cast<uint32_t>(store.bytes.size()));
        response->set_vocabulary(store.vocabulary);
        response->set_bytes(store.bytes.data(), store.bytes.size());
        for (const auto& [key, value] : store.configuration) {
            (*response->mutable_configuration())[key] = value;
        }
        return grpc::Status::OK;
    }

    grpc::Status SetBytes(grpc::ServerContext*, const SetBytesRequest* request,
                          SetBytesResponse* response) override {
        if (!configuration_) return no_store();
        return outcome(configuration_->set_bytes(
                           {request->bytes().begin(), request->bytes().end()}),
                       *response);
    }

    grpc::Status SetConfiguration(grpc::ServerContext*, const SetConfigurationRequest* request,
                                  SetConfigurationResponse* response) override {
        if (!configuration_) return no_store();
        return outcome(configuration_->set_configuration({request->configuration().begin(),
                                                          request->configuration().end()}),
                       *response);
    }

private:
    static grpc::Status no_store() {
        return {grpc::StatusCode::FAILED_PRECONDITION,
                "This machine keeps no non-volatile configuration."};
    }

    template <typename Response>
    static grpc::Status outcome(const std::string& error, Response& response) {
        if (!error.empty()) return {grpc::StatusCode::INVALID_ARGUMENT, error};
        response.set_message("The change takes effect at the next Ctrl-Break.");
        return grpc::Status::OK;
    }

    NonvolatileConfiguration* configuration_;
};

}  // namespace beebium::service

#endif  // BEEBIUM_SERVICE_NONVOLATILE_SERVICE_HPP
