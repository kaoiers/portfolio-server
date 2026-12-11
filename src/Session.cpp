/// @file
/// @brief IOCP 작업 완료 처리와 소켓 송수신 등록.
#include "Session.hpp"

#include <utility>

Session::Session(Socket socket) : m_socket(std::move(socket)) {}

void Session::associate(HANDLE port, ULONG_PTR key) {
    if (!CreateIoCompletionPort(reinterpret_cast<HANDLE>(m_socket.get()), port, key, 0)) {
        throw network_error("CreateIoCompletionPort (socket)", GetLastError());
    }
}

void Session::start() {
    receive();
}

void Session::complete(OVERLAPPED* operation, bool succeeded, DWORD transferred, const PacketHandler& handle) {
    const bool receiving = operation == &m_read.m_overlapped;
    auto& completed = receiving ? m_read : m_write;
    completed.m_pending = false;
    if (m_closing || !succeeded || transferred == 0) {
        close();
        return;
    }
    try {
        if (receiving) {
            m_decoder.append(std::span(m_input).first(transferred), [&](auto type, auto payload) {
                if (!m_closing) {
                    handle(type, payload);
                }
            });
            if (!m_closing) {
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
    if (m_closing) {
        return;
    }
    if (frame.size() > m_max_queued_bytes - m_queued_bytes) {
        close();
        return;
    }
    try {
        m_output.emplace_back(frame.begin(), frame.end());
    } catch (const std::exception&) {
        close();
        return;
    }
    m_queued_bytes += frame.size();
    if (!m_write.m_pending) {
        send();
    }
}

void Session::complete_send(DWORD transferred) {
    m_sent += transferred;
    if (m_sent == m_output.front().size()) {
        m_queued_bytes -= m_output.front().size();
        m_output.pop_front();
        m_sent = 0;
    }
    if (!m_output.empty()) {
        send();
    }
}

void Session::close() {
    m_closing = true;
    m_socket.close();
}

bool Session::drained() const {
    return m_closing && !m_read.m_pending && !m_write.m_pending;
}

void Session::receive() {
    m_read.m_overlapped = {};
    m_receive_flags = 0;
    m_read.m_buffer.buf = reinterpret_cast<char*>(m_input.data());
    m_read.m_buffer.len = static_cast<ULONG>(m_input.size());
    const int result = WSARecv(m_socket.get(), &m_read.m_buffer, 1, nullptr, &m_receive_flags,
                               &m_read.m_overlapped, nullptr);
    // 즉시 성공과 WSA_IO_PENDING 모두 IOCP 완료 통지를 기다린다.
    m_read.m_pending = result != SOCKET_ERROR || WSAGetLastError() == WSA_IO_PENDING;
    if (!m_read.m_pending) {
        close();
    }
}

void Session::send() {
    auto& frame = m_output.front();
    m_write.m_overlapped = {};
    m_write.m_buffer.buf = reinterpret_cast<char*>(frame.data() + m_sent);
    m_write.m_buffer.len = static_cast<ULONG>(frame.size() - m_sent);
    // 덱의 앞 프레임은 완료 통지가 올 때까지 유지한다.
    const int result = WSASend(m_socket.get(), &m_write.m_buffer, 1, nullptr, 0, &m_write.m_overlapped, nullptr);
    m_write.m_pending = result != SOCKET_ERROR || WSAGetLastError() == WSA_IO_PENDING;
    if (!m_write.m_pending) {
        close();
    }
}
