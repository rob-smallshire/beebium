// Copyright © 2026 Robert Smallshire <robert@smallshire.org.uk>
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

// DebuggerControlServiceImpl's definitions (beebium/service/DebuggerService.hpp).

#include "beebium/service/DebuggerService.hpp"

namespace beebium::service {

DebuggerControlServiceImpl::DebuggerControlServiceImpl(CpuDebugTarget& machine)
    : machine_(machine), descriptor_(machine.cpu_descriptor()),
      variables_(machine.debug_variables()) {
    for (size_t i = 0; i < descriptor_.registers.size(); ++i) {
        register_index_[descriptor_.registers[i].name] = i;
    }
    build_condition_scopes();
    machine_.set_breakpoint_hit_callback([this](const beebium::BreakpointEntry& bp, uint32_t pc) {
        if (stop_already_reported()) return;

        // Increment hit counter
        auto& mutable_bp = const_cast<beebium::BreakpointEntry&>(bp);
        ++mutable_bp.hit_count;

        // Evaluate condition (if present; absent = unconditional = stop)
        bool should_stop = true;
        if (bp.condition) {
            const auto cpu_state = condition_cpu_state(bp.hit_count);
            ConditionContext variables{&variables_};
            should_stop = beebium::evaluate(
                *bp.condition, cpu_state, peek_for_condition, &machine_,
                read_condition_variable, &variables) != 0;
        }

        if (!should_stop) return;

        std::ostringstream oss;
        oss << "breakpoint at $" << std::hex << std::uppercase
            << std::setw(4) << std::setfill('0') << pc;
        stop_on_hit({STOP_REASON_BREAKPOINT, oss.str(), std::nullopt}, bp.stop_counterpart);
    });

    machine_.set_watchpoint_hit_callback(
        [this](const beebium::WatchpointEntry& wp, uint32_t addr, uint8_t value, bool is_write, uint32_t pc) {
            if (stop_already_reported()) return;

            // Increment hit counter (available as `hits` in condition expression)
            auto& mutable_wp = const_cast<beebium::WatchpointEntry&>(wp);
            ++mutable_wp.hit_count;

            // Evaluate condition (if present; absent = unconditional = stop)
            ConditionContext variables{&variables_, addr, value, is_write};
            const auto evaluate = [&](const beebium::CompiledExpression& expression) {
                return beebium::evaluate(expression, condition_cpu_state(wp.hit_count),
                                         peek_for_condition, &machine_,
                                         read_condition_variable, &variables);
            };
            if (wp.condition && evaluate(*wp.condition) == 0) return;
            ++mutable_wp.fired_count;

            // The action's writes come just after the access that fired it,
            // here on the emulation thread, which owns the memory. A byte the
            // target does not take is passed over, as at any other moment.
            if (wp.action) {
                for (const auto& write : wp.action->writes) {
                    const auto put = [&](uint32_t at, uint8_t byte) {
                        write_with_optional_pc(machine_, at, byte, write.simulated_pc.has_value(),
                                               write.simulated_pc.value_or(0));
                    };
                    if (write.expression) {
                        put(write.address, static_cast<uint8_t>(evaluate(*write.expression) & 0xFF));
                    }
                    for (size_t i = 0; i < write.data.size(); ++i) {
                        put(write.address + static_cast<uint32_t>(i), write.data[i]);
                    }
                }
                if (wp.action->resume) return;
            }

            std::ostringstream oss;
            oss << (is_write ? "write" : "read") << " watchpoint at $"
                << std::hex << std::uppercase
                << std::setw(4) << std::setfill('0') << addr
                << " = $" << std::setw(2) << static_cast<unsigned>(value);

            WatchpointHitInfo hit_info;
            hit_info.set_watchpoint_id(wp.id);
            hit_info.set_address(addr);
            hit_info.set_value(value);
            hit_info.set_is_write(is_write);
            hit_info.set_pc(pc);
            stop_on_hit({STOP_REASON_WATCHPOINT, oss.str(), hit_info}, wp.stop_counterpart);
        });
}

bool DebuggerControlServiceImpl::on_stepping_thread() const {
    return stepping_thread_.load() == std::this_thread::get_id();
}

bool DebuggerControlServiceImpl::stop_already_reported() const {
    return on_stepping_thread() && step_hit_.has_value();
}

void DebuggerControlServiceImpl::stop_on_hit(StopHit hit, bool stop_counterpart) {
    if (on_stepping_thread()) {
        // This thread is inside a step and holds mutex_ already. The processor
        // is paused, and part-way through the instruction: the step reports the
        // hit when it has finished.
        step_hit_ = std::move(hit);
        if (stop_counterpart) signal_counterpart_stop();
        return;
    }
    machine_.publish_progress();
    std::lock_guard<std::mutex> lock(mutex_);
    halt_reason_ = std::move(hit.halt_reason);
    if (stop_counterpart) signal_counterpart_stop();
    machine_.pause();
    enqueue_event(hit.reason, hit.watchpoint);
}

// Take up to `count` steps, ending early at one that hits something; returns
// how many were taken, with any hit left in step_hit_. mutex_ is held.
template <typename Step>
uint32_t DebuggerControlServiceImpl::take_steps(uint32_t count, Step&& step) {
    step_hit_.reset();
    stepping_thread_.store(std::this_thread::get_id());
    uint32_t taken = 0;
    while (taken < count && !step_hit_) {
        step();
        ++taken;
    }
    stepping_thread_.store(std::thread::id{});
    return taken;
}

// Settle the machine after take_steps and report the hit that ended it, if one
// did, as a run that stopped there does. mutex_ is held.
void DebuggerControlServiceImpl::finish_steps() {
    machine_.finish_step();  // sync the coprocessor to the stopped host
    note_step_end();
    halt_reason_.clear();
    if (!step_hit_) return;
    halt_reason_ = std::move(step_hit_->halt_reason);
    enqueue_event(step_hit_->reason, step_hit_->watchpoint);
    step_hit_.reset();
}

void DebuggerControlServiceImpl::fill_execution_state(ExecutionState* state) {
    state->set_is_running(!machine_.is_paused());
    state->set_cycle_count(machine_.cycle_count());
    state->set_halt_reason(halt_reason_);
    state->set_sequence(machine_.sequence());
    state->set_at_instruction_boundary(at_instruction_boundary());
}

bool DebuggerControlServiceImpl::at_instruction_boundary() const {
    return mid_instruction_sequence_.load() != machine_.sequence();
}

void DebuggerControlServiceImpl::note_step_end() {
    // Only a cycle step leaves the CPU part-way through an instruction: every
    // stop reached by running lands on a boundary (a watchpoint's instruction
    // is completed before the machine stops), as do Reset and Stop. Read here,
    // on the stepping thread with the emulation thread parked, and remembered
    // by the machine's sequence number, which every later cycle, pause,
    // resume or register write advances -- so the record lapses by itself as
    // soon as anything moves the machine on.
    mid_instruction_sequence_.store(machine_.mid_instruction() ? machine_.sequence()
                                                               : kNoMidInstruction);
}

void DebuggerControlServiceImpl::enqueue_event(
    StopReason reason, const std::optional<WatchpointHitInfo>& watchpoint_hit) {
    ExecutionEvent evt;
    evt.reason = reason;
    evt.is_running = !machine_.is_paused();
    evt.cycle_count = machine_.cycle_count();
    evt.sequence = machine_.sequence();
    evt.halt_reason = halt_reason_;
    evt.at_instruction_boundary = at_instruction_boundary();
    if (watchpoint_hit) {
        evt.watchpoint_hit = *watchpoint_hit;
        evt.has_watchpoint_hit = true;
    }
    event_queue_.enqueue(std::move(evt));
    notify_subscribers();
}

void DebuggerControlServiceImpl::update_breakpoint_entries() {
    // Snapshot live hit counts back into service-layer records
    for (const auto& entry : machine_.breakpoint_entries()) {
        for (auto& bp : breakpoints_) {
            if (bp.id == entry.id) {
                bp.hit_count = entry.hit_count;
                break;
            }
        }
    }

    // Rebuild machine entries from enabled records only
    std::vector<beebium::BreakpointEntry> entries;
    entries.reserve(breakpoints_.size());
    for (const auto& bp : breakpoints_) {
        if (!bp.enabled) continue;
        entries.push_back({bp.id,
                          bp.start_address,
                          bp.end_address,
                          bp.stop_counterpart,
                          bp.condition,
                          bp.hit_count});
    }
    machine_.set_breakpoint_entries(std::move(entries));
}

grpc::Status DebuggerControlServiceImpl::GetState(
    grpc::ServerContext* /*context*/,
    const Empty* /*request*/,
    ExecutionState* response) {

    std::lock_guard<std::mutex> lock(mutex_);
    fill_execution_state(response);
    return grpc::Status::OK;
}

grpc::Status DebuggerControlServiceImpl::Run(
    grpc::ServerContext* /*context*/,
    const RunRequest* request,
    RunResponse* response) {

    // A --station auto selection may still be running on the launch thread
    // (issue #67): the port is printed before it, so a client can connect and
    // Run() while it is in progress. Wait (bounded, no locks held) for it to
    // finish -- Econet is enabled when it does -- then resume, so this early
    // Run starts the machine rather than racing the selection. Bounded so the
    // RPC never blocks indefinitely even if selection somehow never signals.
    if (startup_selection_pending_.load(std::memory_order_acquire)) {
        std::unique_lock<std::mutex> lock(startup_mutex_);
        startup_cv_.wait_for(lock, std::chrono::seconds(30), [this] {
            return !startup_selection_pending_.load(std::memory_order_acquire);
        });
    }

    // The counterpart runs first, with none of this debugger's locks held (its
    // own Stop may be waiting on this processor's emulation thread, which a
    // hit callback holding mutex_ would block), so it is running before this
    // processor can advance a cycle. A coprocessor runs only while its host
    // does, so running it first while the host is stopped is harmless.
    bool counterpart_resumed = false;
    if (request->run_counterpart()) {
        if (!counterpart_run_cb_) {
            response->set_success(false);
            response->set_error("no coprocessor is attached, so there is no counterpart to run");
            return grpc::Status::OK;
        }
        counterpart_resumed = counterpart_run_cb_(request->stop_at_current());
    }

    // Execution-state change: serialise with entry mutations (see the mutex
    // ordering note) so a resume cannot slip into a mutation's pause window.
    std::lock_guard<std::mutex> ctrl(control_mutex_);
    std::lock_guard<std::mutex> lock(mutex_);

    if (!machine_.is_paused()) {
        response->set_success(counterpart_resumed);
        if (!counterpart_resumed) response->set_error("already running");
        return grpc::Status::OK;
    }

    resume_locked(request->stop_at_current());
    response->set_success(true);
    return grpc::Status::OK;
}

bool DebuggerControlServiceImpl::run_as_counterpart(bool stop_at_current) {
    std::lock_guard<std::mutex> ctrl(control_mutex_);
    std::lock_guard<std::mutex> lock(mutex_);
    if (!machine_.is_paused()) return false;
    resume_locked(stop_at_current);
    return true;
}

// Resume a paused processor. control_mutex_ and mutex_ are held.
void DebuggerControlServiceImpl::resume_locked(bool stop_at_current) {
    halt_reason_.clear();
    // Enqueue the "running" event BEFORE resuming, so it's in the queue
    // before any breakpoint stop event that might fire immediately.
    {
        ExecutionEvent evt;
        evt.reason = STOP_REASON_UNKNOWN;
        evt.is_running = true;  // explicitly true -- machine is about to resume
        evt.cycle_count = machine_.cycle_count();
        evt.sequence = machine_.sequence();
        evt.at_instruction_boundary = at_instruction_boundary();
        event_queue_.enqueue(std::move(evt));
        notify_subscribers();
    }
    if (!stop_at_current) machine_.step_over_breakpoints_once();
    machine_.resume();
}

grpc::Status DebuggerControlServiceImpl::Stop(
    grpc::ServerContext* /*context*/,
    const Empty* /*request*/,
    StopResponse* response) {

    std::lock_guard<std::mutex> ctrl(control_mutex_);

    // Present the stopped CPU at an instruction boundary. The host's run()
    // completes any instruction it was part-way through as it stops; a
    // coprocessor paused between its host's chunks may still be mid-instruction,
    // so complete it with execution stopped. The halt and wait-for-idle happen
    // before mutex_ is taken, as in Reset, so a hit callback (which takes
    // mutex_) cannot deadlock the wait.
    machine_.pause();
    machine_.with_execution_stopped([&] { machine_.finish_instruction(); });

    std::lock_guard<std::mutex> lock(mutex_);
    halt_reason_ = "stopped by debugger";
    enqueue_event(STOP_REASON_MANUAL);
    response->set_success(true);
    fill_execution_state(response->mutable_state());
    return grpc::Status::OK;
}

grpc::Status DebuggerControlServiceImpl::Reset(
    grpc::ServerContext* /*context*/,
    const Empty* /*request*/,
    ResetResponse* response) {

    std::lock_guard<std::mutex> ctrl(control_mutex_);

    // Reset leaves the machine stopped, so pause first: with_execution_stopped
    // then keeps it paused (it restores the prior state, which is now "paused").
    // The halt and its wait-for-idle happen before mutex_ is taken (inside
    // with_execution_stopped), so the emulation thread's hit callback -- which
    // takes mutex_ -- can never block the wait and deadlock.
    machine_.pause();
    machine_.with_execution_stopped([&] {
        std::lock_guard<std::mutex> lock(mutex_);
        machine_.reset();
        // Complete the reset sequence to the first instruction boundary.
        // A watchpoint on the reset vector is counted, but the reset is the
        // stop: it has nothing more to report.
        take_steps(1, [&] { machine_.step_instruction(); });
        step_hit_.reset();
        halt_reason_.clear();
    });

    response->set_success(true);
    return grpc::Status::OK;
}

grpc::Status DebuggerControlServiceImpl::StepInstruction(
    grpc::ServerContext* /*context*/,
    const StepRequest* request,
    StepResponse* response) {

    // Stepping mutates machine state on this thread; serialise with entry
    // mutations and other execution-state changes via control_mutex_. The
    // machine is already paused (checked below), so no with_execution_stopped.
    std::lock_guard<std::mutex> ctrl(control_mutex_);
    std::lock_guard<std::mutex> lock(mutex_);

    if (!machine_.is_paused()) {
        response->set_success(false);
        response->set_error(kStepWhileRunning);
        return grpc::Status::OK;
    }

    uint32_t count = request->count();
    if (count == 0) count = 1;

    machine_.prepare_for_step();

    uint64_t start_cycle = machine_.cycle_count();
    const uint32_t instructions = take_steps(count, [&] { machine_.step_instruction(); });
    finish_steps();

    response->set_success(true);
    response->set_instructions_executed(instructions);
    response->set_cycles_executed(machine_.cycle_count() - start_cycle);
    fill_execution_state(response->mutable_state());
    return grpc::Status::OK;
}

grpc::Status DebuggerControlServiceImpl::StepCycle(
    grpc::ServerContext* /*context*/,
    const StepRequest* request,
    StepResponse* response) {

    // Stepping mutates machine state on this thread; serialise with entry
    // mutations and other execution-state changes via control_mutex_. The
    // machine is already paused (checked below), so no with_execution_stopped.
    std::lock_guard<std::mutex> ctrl(control_mutex_);
    std::lock_guard<std::mutex> lock(mutex_);

    if (!machine_.is_paused()) {
        response->set_success(false);
        response->set_error(kStepWhileRunning);
        return grpc::Status::OK;
    }

    uint32_t count = request->count();
    if (count == 0) count = 1;

    machine_.prepare_for_step();

    uint64_t start_cycle = machine_.cycle_count();

    take_steps(count, [&] { machine_.step(); });
    finish_steps();

    response->set_success(true);
    response->set_instructions_executed(0);  // Unknown for cycle stepping
    response->set_cycles_executed(machine_.cycle_count() - start_cycle);
    fill_execution_state(response->mutable_state());
    return grpc::Status::OK;
}

grpc::Status DebuggerControlServiceImpl::ReadMemory(
    grpc::ServerContext* /*context*/,
    const ReadMemoryRequest* request,
    ReadMemoryResponse* response) {

    std::lock_guard<std::mutex> lock(mutex_);

    uint32_t address = request->address();
    uint32_t length = request->length();
    bool has_pc = request->has_simulated_pc();
    uint32_t pc = has_pc ? request->simulated_pc() : 0;

    std::string data;
    data.reserve(length);

    for (uint32_t i = 0; i < length && (address + i) <= max_address(); ++i) {
        uint32_t addr = address + i;
        data.push_back(static_cast<char>(
            read_with_optional_pc(machine_, addr, has_pc, pc)));
    }

    response->set_data(std::move(data));
    return grpc::Status::OK;
}

grpc::Status DebuggerControlServiceImpl::WriteMemory(
    grpc::ServerContext* /*context*/,
    const WriteMemoryRequest* request,
    WriteMemoryResponse* response) {

    // Writing guest memory mutates state the emulation loop reads and writes
    // every bus cycle, so halt the executing thread across the write (the same
    // lock order as the entry mutators).
    return with_execution_change([&]() -> grpc::Status {
        uint32_t address = request->address();
        const std::string& data = request->data();
        bool has_pc = request->has_simulated_pc();
        uint32_t pc = has_pc ? request->simulated_pc() : 0;

        // Stop at the first byte the target does not take, and say where:
        // the bytes before it stay written.
        for (size_t i = 0; i < data.size() && (address + i) <= max_address(); ++i) {
            const auto addr = static_cast<uint32_t>(address + i);
            if (!write_with_optional_pc(machine_, addr, static_cast<uint8_t>(data[i]), has_pc, pc)) {
                std::ostringstream message;
                message << "Memory at $" << std::hex << std::uppercase << std::setw(4)
                        << std::setfill('0') << addr << " cannot be written by the debugger on "
                        << machine_.machine_type() << std::dec << "; " << i << " of "
                        << data.size() << " bytes were written.";
                return grpc::Status(grpc::StatusCode::FAILED_PRECONDITION, message.str());
            }
        }

        response->set_success(true);
        return grpc::Status::OK;
    });
}

grpc::Status DebuggerControlServiceImpl::PeekMemory(
    grpc::ServerContext* /*context*/,
    const PeekMemoryRequest* request,
    PeekMemoryResponse* response) {

    std::lock_guard<std::mutex> lock(mutex_);

    uint32_t address = request->address();
    uint32_t length = request->length();
    bool has_pc = request->has_simulated_pc();
    uint32_t pc = has_pc ? request->simulated_pc() : 0;

    std::string data;
    data.reserve(length);

    for (uint32_t i = 0; i < length && (address + i) <= max_address(); ++i) {
        uint32_t addr = address + i;
        data.push_back(static_cast<char>(
            peek_with_optional_pc(machine_, addr, has_pc, pc)));
    }

    response->set_data(std::move(data));
    return grpc::Status::OK;
}

grpc::Status DebuggerControlServiceImpl::GetMemoryRegions(
    grpc::ServerContext* /*context*/,
    const GetMemoryRegionsRequest* /*request*/,
    GetMemoryRegionsResponse* response) {

    std::lock_guard<std::mutex> lock(mutex_);

    // Get machine type from hardware
    response->set_machine_type(std::string(machine_.machine_type()));

    // Get regions from hardware
    auto regions = machine_.get_memory_regions();
    for (const auto& region : regions) {
        auto* pb_region = response->add_regions();
        pb_region->set_name(std::string(region.name));
        pb_region->set_base_address(region.base_address);
        pb_region->set_size(region.size);
        pb_region->set_readable(beebium::has_flag(region.flags, beebium::RegionFlags::Readable));
        pb_region->set_writable(beebium::has_flag(region.flags, beebium::RegionFlags::Writable));
        pb_region->set_has_side_effects(beebium::has_flag(region.flags, beebium::RegionFlags::HasSideEffects));
        pb_region->set_populated(beebium::has_flag(region.flags, beebium::RegionFlags::Populated));
        pb_region->set_active(beebium::has_flag(region.flags, beebium::RegionFlags::Active));
    }

    return grpc::Status::OK;
}

grpc::Status DebuggerControlServiceImpl::PeekRegion(
    grpc::ServerContext* /*context*/,
    const RegionAccessRequest* request,
    RegionAccessResponse* response) {

    std::lock_guard<std::mutex> lock(mutex_);

    const std::string& region_name = request->region_name();
    uint32_t address = request->address();
    uint32_t length = request->length();

    try {
        std::string data;
        data.reserve(length);

        for (uint32_t i = 0; i < length; ++i) {
            data.push_back(static_cast<char>(
                machine_.peek_region(region_name, address + i)));
        }

        response->set_data(std::move(data));
        return grpc::Status::OK;
    } catch (const std::invalid_argument& e) {
        return grpc::Status(grpc::StatusCode::INVALID_ARGUMENT, e.what());
    }
}

grpc::Status DebuggerControlServiceImpl::ReadRegion(
    grpc::ServerContext* /*context*/,
    const RegionAccessRequest* request,
    RegionAccessResponse* response) {

    std::lock_guard<std::mutex> lock(mutex_);

    const std::string& region_name = request->region_name();
    uint32_t address = request->address();
    uint32_t length = request->length();

    try {
        std::string data;
        data.reserve(length);

        for (uint32_t i = 0; i < length; ++i) {
            data.push_back(static_cast<char>(
                machine_.read_region(region_name, address + i)));
        }

        response->set_data(std::move(data));
        return grpc::Status::OK;
    } catch (const std::invalid_argument& e) {
        return grpc::Status(grpc::StatusCode::INVALID_ARGUMENT, e.what());
    }
}

grpc::Status DebuggerControlServiceImpl::WriteRegion(
    grpc::ServerContext* /*context*/,
    const WriteRegionRequest* request,
    WriteRegionResponse* response) {

    // A region write reaches the same live device/memory storage as WriteMemory;
    // halt the executing thread across it.
    return with_execution_change([&]() -> grpc::Status {
        const std::string& region_name = request->region_name();
        uint32_t address = request->address();
        const std::string& data = request->data();

        try {
            for (size_t i = 0; i < data.size(); ++i) {
                machine_.write_region(region_name, address + static_cast<uint32_t>(i),
                    static_cast<uint8_t>(data[i]));
            }

            response->set_success(true);
            return grpc::Status::OK;
        } catch (const std::invalid_argument& e) {
            response->set_success(false);
            response->set_error(e.what());
            return grpc::Status::OK;
        }
    });
}

grpc::Status DebuggerControlServiceImpl::AddBreakpoint(
    grpc::ServerContext* /*context*/,
    const AddBreakpointRequest* request,
    AddBreakpointResponse* response) {
  return with_execution_change([&]() -> grpc::Status {

    uint32_t start = request->start_address();
    uint32_t end = request->end_address();
    // end_address == 0 means single-address breakpoint [start, start+1)
    if (end == 0) end = start + 1;
    if (start > max_address()
        || static_cast<uint64_t>(end) > static_cast<uint64_t>(max_address()) + 1
        || start >= end) {
        response->set_success(false);
        return grpc::Status::OK;
    }

    // Parse optional condition expression
    std::optional<beebium::CompiledExpression> condition;
    if (!request->condition().empty()) {
        auto result = beebium::compile(request->condition(), descriptor_, breakpoint_scope_);
        if (std::holds_alternative<std::string>(result)) {
            response->set_success(false);
            return grpc::Status(grpc::StatusCode::INVALID_ARGUMENT,
                                std::get<std::string>(result));
        }
        condition = std::get<beebium::CompiledExpression>(std::move(result));
    }

    bool enabled = request->has_enabled() ? request->enabled() : true;

    uint32_t id = next_breakpoint_id_++;
    breakpoints_.push_back({id, start, end, request->stop_counterpart(),
                           std::move(condition), enabled, 0});
    update_breakpoint_entries();

    response->set_success(true);
    response->set_id(id);
    return grpc::Status::OK;
  });
}

grpc::Status DebuggerControlServiceImpl::RemoveBreakpoint(
    grpc::ServerContext* /*context*/,
    const RemoveBreakpointRequest* request,
    RemoveBreakpointResponse* response) {
  return with_execution_change([&]() -> grpc::Status {

    uint32_t id = request->id();
    auto it = std::find_if(breakpoints_.begin(), breakpoints_.end(),
        [id](const BreakpointRecord& bp) { return bp.id == id; });

    if (it != breakpoints_.end()) {
        breakpoints_.erase(it);
        update_breakpoint_entries();
        response->set_success(true);
    } else {
        response->set_success(false);
    }

    return grpc::Status::OK;
  });
}

grpc::Status DebuggerControlServiceImpl::EnableBreakpoint(
    grpc::ServerContext* /*context*/,
    const EnableBreakpointRequest* request,
    EnableBreakpointResponse* response) {
  return with_execution_change([&]() -> grpc::Status {

    uint32_t id = request->id();
    auto it = std::find_if(breakpoints_.begin(), breakpoints_.end(),
        [id](const BreakpointRecord& bp) { return bp.id == id; });
    if (it == breakpoints_.end()) {
        response->set_success(false);
        return grpc::Status::OK;
    }
    if (it->enabled != request->enabled()) {
        it->enabled = request->enabled();
        update_breakpoint_entries();
    }
    response->set_success(true);
    return grpc::Status::OK;
  });
}

grpc::Status DebuggerControlServiceImpl::ListBreakpoints(
    grpc::ServerContext* /*context*/,
    const Empty* /*request*/,
    ListBreakpointsResponse* response) {

    // Live hit counts are plain integers the emulation loop bumps in the hit
    // callback (kept plain, not atomic, so the entry vectors stay trivially
    // sortable and copyable and the hot path pays nothing). The only
    // cross-thread reader is here, so halt the executing thread across the read:
    // wait_until_idle inside with_execution_stopped establishes the
    // happens-before with the callback's last write. is_paused() alone is not
    // enough -- the loop can still be finishing a run() chunk when a pause is
    // observed.
    return with_execution_change([&]() -> grpc::Status {
        const auto& live_entries = machine_.breakpoint_entries();
        for (const auto& bp : breakpoints_) {
            auto* pb_bp = response->add_breakpoints();
            pb_bp->set_id(bp.id);
            pb_bp->set_start_address(bp.start_address);
            pb_bp->set_end_address(bp.end_address);
            if (bp.condition) {
                pb_bp->set_condition(bp.condition->source);
            }
            pb_bp->set_stop_counterpart(bp.stop_counterpart);
            pb_bp->set_enabled(bp.enabled);
            // Enabled breakpoints have a live machine entry with the current
            // count; disabled ones do not, so fall back to the last snapshot.
            bool found = false;
            if (bp.enabled) {
                for (const auto& entry : live_entries) {
                    if (entry.id == bp.id) {
                        pb_bp->set_hit_count(entry.hit_count);
                        found = true;
                        break;
                    }
                }
            }
            if (!found) {
                pb_bp->set_hit_count(bp.hit_count);
            }
        }
        return grpc::Status::OK;
    });
}

grpc::Status DebuggerControlServiceImpl::ClearBreakpoints(
    grpc::ServerContext* /*context*/,
    const Empty* /*request*/,
    ClearBreakpointsResponse* response) {
  return with_execution_change([&]() -> grpc::Status {

    uint32_t count = static_cast<uint32_t>(breakpoints_.size());
    breakpoints_.clear();
    update_breakpoint_entries();

    response->set_count_removed(count);
    return grpc::Status::OK;
  });
}

//////////////////////////////////////////////////////////////////////////////
// Watchpoint RPCs - DebuggerControlServiceImpl
//////////////////////////////////////////////////////////////////////////////

void DebuggerControlServiceImpl::update_watchpoint_entries() {
    // Snapshot live hit counts back into service-layer records
    for (const auto& entry : machine_.watchpoint_entries()) {
        for (auto& wp : watchpoints_) {
            if (wp.id == entry.id) {
                wp.hit_count = entry.hit_count;
                wp.fired_count = entry.fired_count;
                break;
            }
        }
    }

    // Rebuild machine entries from enabled records only
    std::vector<beebium::WatchpointEntry> entries;
    entries.reserve(watchpoints_.size());
    for (const auto& wp : watchpoints_) {
        if (!wp.enabled) continue;
        entries.push_back({wp.id,
                          wp.start_address,
                          wp.end_address,
                          wp.type,
                          wp.stop_counterpart,
                          wp.condition,
                          wp.hit_count,
                          wp.action,
                          wp.fired_count});
    }
    machine_.set_watchpoint_entries(std::move(entries));
}

void DebuggerControlServiceImpl::signal_counterpart_stop() {
    if (counterpart_stop_cb_)
        counterpart_stop_cb_();
}

grpc::Status DebuggerControlServiceImpl::AddWatchpoint(
    grpc::ServerContext* /*context*/,
    const AddWatchpointRequest* request,
    AddWatchpointResponse* response) {
  return with_execution_change([&]() -> grpc::Status {

    uint32_t start = request->start_address();
    uint32_t end = request->end_address();
    if (start > max_address()
        || static_cast<uint64_t>(end) > static_cast<uint64_t>(max_address()) + 1
        || start >= end) {
        response->set_success(false);
        return grpc::Status::OK;
    }

    beebium::WatchType type;
    switch (request->type()) {
        case WATCHPOINT_READ:  type = beebium::WATCH_READ; break;
        case WATCHPOINT_WRITE: type = beebium::WATCH_WRITE; break;
        default:               type = beebium::WATCH_BOTH; break;
    }

    // Parse optional condition expression
    std::optional<beebium::CompiledExpression> condition;
    if (!request->condition().empty()) {
        auto result = beebium::compile(request->condition(), descriptor_, watchpoint_scope_);
        if (std::holds_alternative<std::string>(result)) {
            response->set_success(false);
            return grpc::Status(grpc::StatusCode::INVALID_ARGUMENT,
                                std::get<std::string>(result));
        }
        condition = std::get<beebium::CompiledExpression>(std::move(result));
    }

    std::optional<beebium::WatchAction> action;
    if (request->has_action()) {
        action.emplace();
        action->resume = request->action().resume();
        for (const auto& write : request->action().writes()) {
            beebium::WatchActionWrite entry;
            entry.address = write.address();
            if (write.has_simulated_pc()) entry.simulated_pc = write.simulated_pc();
            size_t length = write.data().size();
            if (write.content_case() == WatchpointWrite::kExpression) {
                auto result = beebium::compile(write.expression(), descriptor_, watchpoint_scope_);
                if (std::holds_alternative<std::string>(result)) {
                    response->set_success(false);
                    return grpc::Status(grpc::StatusCode::INVALID_ARGUMENT,
                                        std::get<std::string>(result));
                }
                entry.expression = std::get<beebium::CompiledExpression>(std::move(result));
                length = 1;
            } else {
                entry.data.assign(write.data().begin(), write.data().end());
            }
            const uint64_t last = static_cast<uint64_t>(write.address()) + length;
            if (length == 0 || last > static_cast<uint64_t>(max_address()) + 1) {
                std::ostringstream message;
                message << "A watchpoint action's write of " << length
                        << " bytes at $" << std::hex << std::uppercase << write.address()
                        << " does not fit the address space, which ends at $" << max_address() << ".";
                response->set_success(false);
                return grpc::Status(grpc::StatusCode::OUT_OF_RANGE, message.str());
            }
            action->writes.push_back(std::move(entry));
        }
    }

    bool enabled = request->has_enabled() ? request->enabled() : true;

    uint32_t id = next_watchpoint_id_++;
    watchpoints_.push_back({id, start, end, type, request->stop_counterpart(),
                           std::move(condition), enabled, 0, std::move(action), 0});
    update_watchpoint_entries();

    response->set_success(true);
    response->set_id(id);
    return grpc::Status::OK;
  });
}

grpc::Status DebuggerControlServiceImpl::RemoveWatchpoint(
    grpc::ServerContext* /*context*/,
    const RemoveWatchpointRequest* request,
    RemoveWatchpointResponse* response) {
  return with_execution_change([&]() -> grpc::Status {

    uint32_t id = request->id();
    auto it = std::find_if(watchpoints_.begin(), watchpoints_.end(),
        [id](const WatchpointRecord& wp) { return wp.id == id; });

    if (it != watchpoints_.end()) {
        watchpoints_.erase(it);
        update_watchpoint_entries();
        response->set_success(true);
    } else {
        response->set_success(false);
    }

    return grpc::Status::OK;
  });
}

grpc::Status DebuggerControlServiceImpl::EnableWatchpoint(
    grpc::ServerContext* /*context*/,
    const EnableWatchpointRequest* request,
    EnableWatchpointResponse* response) {
  return with_execution_change([&]() -> grpc::Status {

    uint32_t id = request->id();
    auto it = std::find_if(watchpoints_.begin(), watchpoints_.end(),
        [id](const WatchpointRecord& wp) { return wp.id == id; });
    if (it == watchpoints_.end()) {
        response->set_success(false);
        return grpc::Status::OK;
    }
    if (it->enabled != request->enabled()) {
        it->enabled = request->enabled();
        update_watchpoint_entries();
    }
    response->set_success(true);
    return grpc::Status::OK;
  });
}

grpc::Status DebuggerControlServiceImpl::ListWatchpoints(
    grpc::ServerContext* /*context*/,
    const Empty* /*request*/,
    ListWatchpointsResponse* response) {

    // See ListBreakpoints: live hit counts are read with the executing thread
    // halted so the read is ordered after the callback's last write.
    return with_execution_change([&]() -> grpc::Status {
        const auto& live_entries = machine_.watchpoint_entries();
        for (const auto& wp : watchpoints_) {
            auto* pb_wp = response->add_watchpoints();
            pb_wp->set_id(wp.id);
            pb_wp->set_start_address(wp.start_address);
            pb_wp->set_end_address(wp.end_address);
            switch (wp.type) {
                case beebium::WATCH_READ:  pb_wp->set_type(WATCHPOINT_READ); break;
                case beebium::WATCH_WRITE: pb_wp->set_type(WATCHPOINT_WRITE); break;
                default:                   pb_wp->set_type(WATCHPOINT_BOTH); break;
            }
            if (wp.condition) {
                pb_wp->set_condition(wp.condition->source);
            }
            pb_wp->set_stop_counterpart(wp.stop_counterpart);
            pb_wp->set_enabled(wp.enabled);
            if (wp.action) {
                auto* pb_action = pb_wp->mutable_action();
                pb_action->set_resume(wp.action->resume);
                for (const auto& write : wp.action->writes) {
                    auto* pb_write = pb_action->add_writes();
                    pb_write->set_address(write.address);
                    if (write.expression) {
                        pb_write->set_expression(write.expression->source);
                    } else {
                        pb_write->set_data(std::string(write.data.begin(), write.data.end()));
                    }
                    if (write.simulated_pc) pb_write->set_simulated_pc(*write.simulated_pc);
                }
            }
            bool found = false;
            if (wp.enabled) {
                for (const auto& entry : live_entries) {
                    if (entry.id == wp.id) {
                        pb_wp->set_hit_count(entry.hit_count);
                        pb_wp->set_fired_count(entry.fired_count);
                        found = true;
                        break;
                    }
                }
            }
            if (!found) {
                pb_wp->set_hit_count(wp.hit_count);
                pb_wp->set_fired_count(wp.fired_count);
            }
        }
        return grpc::Status::OK;
    });
}

grpc::Status DebuggerControlServiceImpl::ClearWatchpoints(
    grpc::ServerContext* /*context*/,
    const Empty* /*request*/,
    ClearWatchpointsResponse* response) {
  return with_execution_change([&]() -> grpc::Status {

    uint32_t count = static_cast<uint32_t>(watchpoints_.size());
    watchpoints_.clear();
    update_watchpoint_entries();

    response->set_count_removed(count);
    return grpc::Status::OK;
  });
}

//////////////////////////////////////////////////////////////////////////////
// Event Streaming - DebuggerControlServiceImpl
//////////////////////////////////////////////////////////////////////////////

grpc::Status DebuggerControlServiceImpl::WatchExecutionState(
    grpc::ServerContext* context,
    const WatchExecutionStateRequest* /*request*/,
    grpc::ServerWriter<ExecutionStateEvent>* writer) {

    // Register this subscriber
    auto subscriber = add_subscriber();

    // Send initial state immediately
    {
        ExecutionStateEvent event;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            fill_execution_state(event.mutable_state());
        }
        if (!writer->Write(event)) {
            remove_subscriber(subscriber);
            return grpc::Status::OK;
        }
    }

    // Process events from per-subscriber queue
    while (!context->IsCancelled()) {
        // Wait for events on this subscriber's queue
        {
            std::unique_lock<std::mutex> lock(subscriber->mutex);
            subscriber->cv.wait_for(lock, std::chrono::milliseconds(100),
                [&subscriber, context] {
                    return !subscriber->queue.empty() || subscriber->events_pending
                        || context->IsCancelled();
                });
            subscriber->events_pending = false;
        }

        if (context->IsCancelled()) {
            break;
        }

        // Drain SPSC queue into all subscriber queues (first waker wins)
        drain_and_fanout();

        // Process this subscriber's queue
        while (true) {
            ExecutionEvent evt;
            {
                std::lock_guard<std::mutex> lock(subscriber->mutex);
                if (subscriber->queue.empty()) break;
                evt = std::move(subscriber->queue.front());
                subscriber->queue.pop();
            }

            ExecutionStateEvent proto_event;
            proto_event.set_reason(evt.reason);
            proto_event.mutable_state()->set_is_running(evt.is_running);
            proto_event.mutable_state()->set_cycle_count(evt.cycle_count);
            proto_event.mutable_state()->set_sequence(evt.sequence);
            proto_event.mutable_state()->set_halt_reason(evt.halt_reason);
            proto_event.mutable_state()->set_at_instruction_boundary(evt.at_instruction_boundary);
            proto_event.set_message(evt.halt_reason);
            if (evt.has_watchpoint_hit) {
                *proto_event.mutable_watchpoint_hit() = evt.watchpoint_hit;
            }
            if (!writer->Write(proto_event)) {
                remove_subscriber(subscriber);
                return grpc::Status::OK;
            }
        }
    }

    remove_subscriber(subscriber);

    return grpc::Status::OK;
}

//////////////////////////////////////////////////////////////////////////////
// CPU State - DebuggerControlServiceImpl
//////////////////////////////////////////////////////////////////////////////

beebium::ExprCpuState DebuggerControlServiceImpl::condition_cpu_state(uint64_t hits) {
    return {read_condition_register, &machine_, machine_.cycle_count(), hits};
}

uint64_t DebuggerControlServiceImpl::read_condition_register(void* context, uint32_t index) {
    return static_cast<const CpuDebugTarget*>(context)->register_value(index);
}

uint8_t DebuggerControlServiceImpl::peek_for_condition(void* context, uint32_t addr) {
    return static_cast<const CpuDebugTarget*>(context)->peek(addr);
}

grpc::Status DebuggerControlServiceImpl::GetCpuDescriptor(
    grpc::ServerContext* /*context*/,
    const Empty* /*request*/,
    ::beebium::CpuDescriptor* response) {

    response->set_family(descriptor_.family);
    response->set_address_bits(descriptor_.address_bits);
    response->set_little_endian(descriptor_.little_endian);
    for (const auto& reg : descriptor_.registers) {
        auto* pb_reg = response->add_registers();
        pb_reg->set_name(reg.name);
        pb_reg->set_width_bits(reg.width_bits);
        pb_reg->set_role(static_cast<::beebium::RegisterRole>(reg.role));
        for (const auto& flag : reg.flag_names) {
            pb_reg->add_flag_names(flag);
        }
    }
    for (const auto& signal : descriptor_.signals) {
        response->add_signals(signal);
    }
    auto add_variable = [&](std::string_view name, std::string_view description,
                            ConditionVariableScope scope) {
        auto* variable = response->add_condition_variables();
        variable->set_name(std::string(name));
        variable->set_description(std::string(description));
        variable->set_scope(scope);
    };
    for (const auto& built_in : beebium::expression_built_ins(descriptor_)) {
        add_variable(built_in.name, built_in.description, CONDITION_VARIABLE_BUILT_IN);
    }
    for (const auto& variable : variables_) {
        add_variable(variable.name, variable.description,
                     variable.watchpoint_only ? CONDITION_VARIABLE_WATCHPOINT
                                              : CONDITION_VARIABLE_MACHINE);
    }
    for (const auto& access : WATCHPOINT_ACCESS_VARIABLES) {
        add_variable(access.name, access.description, CONDITION_VARIABLE_WATCHPOINT);
    }
    return grpc::Status::OK;
}

uint64_t DebuggerControlServiceImpl::read_condition_variable(void* context, uint32_t slot) {
    const auto& condition = *static_cast<const ConditionContext*>(context);
    switch (slot) {
        case SLOT_ADDR: return condition.addr;
        case SLOT_VALUE: return condition.value;
        case SLOT_WRITE: return condition.write ? 1 : 0;
        default: return (*condition.variables)[slot].read();
    }
}

void DebuggerControlServiceImpl::build_condition_scopes() {
    const std::string machine(machine_.machine_type());
    // A name the condition cannot use is answered with every name it can:
    // this CPU's registers and flags and the counters, then the machine's.
    std::vector<std::string> machine_names, watchpoint_names;
    for (const auto& built_in : beebium::expression_built_ins(descriptor_)) {
        machine_names.push_back(built_in.name);
        watchpoint_names.push_back(built_in.name);
    }
    for (uint32_t slot = 0; slot < variables_.size(); ++slot) {
        const std::string name(variables_[slot].name);
        if (!variables_[slot].watchpoint_only) {
            breakpoint_scope_.variables.emplace_back(name, slot);
            machine_names.push_back(name);
        }
        watchpoint_scope_.variables.emplace_back(name, slot);
        watchpoint_names.push_back(name);
    }
    // In WATCHPOINT_ACCESS_VARIABLES order: addr, value, write.
    uint32_t access_slot = SLOT_ADDR;
    for (const auto& access : WATCHPOINT_ACCESS_VARIABLES) {
        watchpoint_scope_.variables.emplace_back(std::string(access.name), access_slot++);
        watchpoint_names.emplace_back(access.name);
    }
    auto listed = [](const std::vector<std::string>& names) {
        std::string list;
        for (const auto& name : names) list += (list.empty() ? "" : ", ") + name;
        return list.empty() ? std::string("none") : list;
    };
    breakpoint_scope_.unknown_name =
        [machine, available = listed(machine_names), watchpoint_scope = watchpoint_scope_.variables](
            std::string_view name) {
            for (const auto& [watch_name, slot] : watchpoint_scope) {
                if (name == watch_name) {
                    return "no variable '" + std::string(name) + "' in a breakpoint condition on " +
                           machine + ": it is for watchpoint conditions only";
                }
            }
            return "no variable '" + std::string(name) + "' on " + machine +
                   "; available: " + available;
        };
    watchpoint_scope_.unknown_name = [machine, available = listed(watchpoint_names)](
                                         std::string_view name) {
        return "no variable '" + std::string(name) + "' on " + machine +
               "; available: " + available;
    };
}

grpc::Status DebuggerControlServiceImpl::GetCpuState(
    grpc::ServerContext* /*context*/,
    const Empty* /*request*/,
    CpuState* response) {

    std::lock_guard<std::mutex> lock(mutex_);
    for (size_t i = 0; i < descriptor_.registers.size(); ++i) {
        auto* rv = response->add_registers();
        rv->set_name(descriptor_.registers[i].name);
        rv->set_value(machine_.register_value(i));
    }
    for (size_t i = 0; i < descriptor_.signals.size(); ++i) {
        cpu::SignalStateValue s = machine_.signal_state(i);
        auto* ss = response->add_signals();
        ss->set_name(descriptor_.signals[i]);
        ss->set_asserted(s.asserted);
        ss->set_pending(s.pending);
        ss->set_in_handler(s.in_handler);
    }
    response->set_cycle_count(machine_.cycle_count());
    return grpc::Status::OK;
}

grpc::Status DebuggerControlServiceImpl::SetCpuState(
    grpc::ServerContext* /*context*/,
    const CpuState* request,
    CpuState* response) {

    // Writing CPU registers races the executing thread just as memory writes
    // do, so halt it across the write and read-back.
    return with_execution_change([&]() -> grpc::Status {
        // Reject any register name the CPU does not have, naming the offenders,
        // so a typo fails loudly rather than being silently ignored.
        std::string unknown;
        for (const auto& rv : request->registers()) {
            if (register_index_.find(rv.name()) == register_index_.end()) {
                if (!unknown.empty()) unknown += ", ";
                unknown += rv.name();
            }
        }
        if (!unknown.empty()) {
            return grpc::Status(grpc::StatusCode::INVALID_ARGUMENT,
                                "unknown register(s): " + unknown);
        }

        // A write between the cycles of an instruction corrupts it: it fetches
        // its remaining operands from the new PC, or its final register write
        // overwrites the new value. Refuse rather than defer, so the caller
        // never sees a state that is not the one it will get.
        if (machine_.mid_instruction()) {
            return grpc::Status(grpc::StatusCode::FAILED_PRECONDITION,
                                "CPU is mid-instruction after StepCycle; call StepInstruction(1) "
                                "to reach the next instruction boundary before writing registers");
        }

        // Apply the given subset by name.
        for (const auto& rv : request->registers()) {
            machine_.set_register_value(register_index_.at(rv.name()), rv.value());
        }

        // Read back the resulting full state under the same halt, so the write
        // and the returned snapshot are atomic (no instruction can execute in
        // between).
        for (size_t i = 0; i < descriptor_.registers.size(); ++i) {
            auto* out = response->add_registers();
            out->set_name(descriptor_.registers[i].name);
            out->set_value(machine_.register_value(i));
        }
        for (size_t i = 0; i < descriptor_.signals.size(); ++i) {
            cpu::SignalStateValue s = machine_.signal_state(i);
            auto* ss = response->add_signals();
            ss->set_name(descriptor_.signals[i]);
            ss->set_asserted(s.asserted);
            ss->set_pending(s.pending);
            ss->set_in_handler(s.in_handler);
        }
        response->set_cycle_count(machine_.cycle_count());
        return grpc::Status::OK;
    });
}

}  // namespace beebium::service
