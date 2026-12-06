/// @file
/// @brief IOCP 작업 완료 처리와 소켓 송수신 등록.
#include "Session.hpp"

Session::Session(Socket socket) : socket_(std::move(socket)) {}

void Session::associate(HANDLE port, ULONG_PTR key) {
    if (!CreateIoCompletionPort(reinterpret_cast<HANDLE>(socket_.get()), port, key, 0)) {
        throw network_error("CreateIoCompletionPort (socket)", GetLastError());
    }
}

void Session::start() {
    receive();
}

void Session::complete(OVERLAPPED* operation, bool succeeded, DWORD transferred, const PacketHandler& handle) {
    const bool receiving = operation == &read_.overlapped;
    auto& completed = receiving ? read_ : write_;
    completed.pending = false;
    if (closing_ || !succeeded || transferred == 0) {
        close();
        return;
    }
    try {
        if (receiving) {
            decoder_.append(std::span(input_).first(transferred), [&](auto type, auto payload) {
                if (!closing_) {
                    handle(type, payload);
                }
            });
            if (!closing_) {
                receive();
            }
        } else {
            complete_send(transferred);
        }
    } catch (const std::exception&) {
        close();
    }
}

void Session::enqueue(std::span<const std::uint8_t> frame) noexcept {
    if (closing_) {
        return;
    }
    if (frame.size() > max_queued_bytes - queued_bytes_) {
        close();
        return;
    }
    try {
        output_.emplace_back(frame.begin(), frame.end());
    } catch (const std::exception&) {
        close();
        return;
    }
    queued_bytes_ += frame.size();
    if (!write_.pending) {
        send();
    }
}

void Session::complete_send(DWORD transferred) {
    sent_ += transferred;
    if (sent_ == output_.front().size()) {
        queued_bytes_ -= output_.front().size();
        output_.pop_front();
        sent_ = 0;
    }
    if (!output_.empty()) {
        send();
    }
}

void Session::close() {
    closing_ = true;
    socket_.close();
}

bool Session::drained() const {
    return closing_ && !read_.pending && !write_.pending;
}

void Session::receive() {
    read_.overlapped = {};
    receive_flags_ = 0;
    read_.buffer.buf = reinterpret_cast<char*>(input_.data());
    read_.buffer.len = static_cast<ULONG>(input_.size());
    const int result = WSARecv(socket_.get(), &read_.buffer, 1, nullptr, &receive_flags_,
                               &read_.overlapped, nullptr);
    // 즉시 성공과 WSA_IO_PENDING 모두 IOCP 완료 통지를 기다린다.
    read_.pending = result != SOCKET_ERROR || WSAGetLastError() == WSA_IO_PENDING;
    if (!read_.pending) {
        close();
    }
}

void Session::send() {
    auto& frame = output_.front();
    write_.overlapped = {};
    write_.buffer.buf = reinterpret_cast<char*>(frame.data() + sent_);
    write_.buffer.len = static_cast<ULONG>(frame.size() - sent_);
    // 덱의 앞 프레임은 완료 통지가 올 때까지 유지한다.
    const int result = WSASend(socket_.get(), &write_.buffer, 1, nullptr, 0, &write_.overlapped, nullptr);
    write_.pending = result != SOCKET_ERROR || WSAGetLastError() == WSA_IO_PENDING;
    if (!write_.pending) {
        close();
    }
}
