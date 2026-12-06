/// @file
/// @brief IOCP 작업 완료 처리와 소켓 송수신 등록.
#include "Session.hpp"

#include "PacketHandlers.hpp"

Session::Session(Socket socket) : socket_(std::move(socket)) {}

void Session::associate(HANDLE port, ULONG_PTR key) {
    if (!CreateIoCompletionPort(reinterpret_cast<HANDLE>(socket_.get()), port, key, 0)) {
        throw network_error("CreateIoCompletionPort (socket)", GetLastError());
    }
}

bool Session::start() {
    std::scoped_lock lock(mutex_);
    return receive();
}

bool Session::complete(bool succeeded, DWORD transferred) {
    std::scoped_lock lock(mutex_);
    if (state_ == State::closing || !succeeded || transferred == 0) {
        return fail();
    }

    // 세션마다 작업 하나만 등록하므로 완료 통지를 받은 뒤 OVERLAPPED와 버퍼를 재사용할 수 있다.
    try {
        return state_ == State::sending ? complete_send(transferred) : complete_receive(transferred);
    } catch (const std::exception&) {
        return fail();
    }
}

bool Session::complete_receive(DWORD transferred) {
    decoder_.append(std::span(input_).first(transferred),
        [this](protocol::Type type, std::span<const std::uint8_t> payload) {
            const auto frame = protocol::respond(type, payload);
            output_.insert(output_.end(), frame.begin(), frame.end());
        });
    return output_.empty() ? receive() : send();
}

bool Session::complete_send(DWORD transferred) {
    sent_ += transferred;
    if (sent_ < output_.size()) {
        return send();
    }
    output_.clear();
    sent_ = 0;
    return receive();
}

void Session::close() {
    std::scoped_lock lock(mutex_);
    fail();
}

bool Session::receive() {
    state_ = State::receiving;
    operation_ = {};
    receive_flags_ = 0;
    buffer_.buf = reinterpret_cast<char*>(input_.data());
    buffer_.len = static_cast<ULONG>(input_.size());
    const int result = WSARecv(socket_.get(), &buffer_, 1, nullptr, &receive_flags_, &operation_, nullptr);
    // 즉시 성공과 WSA_IO_PENDING 모두 IOCP 완료 통지를 기다린다.
    if (result == SOCKET_ERROR && WSAGetLastError() != WSA_IO_PENDING) {
        return fail();
    }
    return true;
}

bool Session::send() {
    state_ = State::sending;
    operation_ = {};
    buffer_.buf = reinterpret_cast<char*>(output_.data() + sent_);
    buffer_.len = static_cast<ULONG>(output_.size() - sent_);
    const int result = WSASend(socket_.get(), &buffer_, 1, nullptr, 0, &operation_, nullptr);
    // 송신 완료 통지가 오기 전까지 output_이 가리키는 메모리를 유지한다.
    if (result == SOCKET_ERROR && WSAGetLastError() != WSA_IO_PENDING) {
        return fail();
    }
    return true;
}

bool Session::fail() {
    state_ = State::closing;
    socket_.close();
    return false;
}
