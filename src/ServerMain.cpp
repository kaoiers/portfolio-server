/// @file
/// @brief 서버 시작 및 Windows 콘솔 종료 신호 전달.
#include "IocpServer.hpp"

#include <iostream>

namespace {

// 이벤트는 프로세스 수명 동안 유효하므로 콘솔 핸들러와 닫기 작업이 경합하지 않는다.
HANDLE stop_event{};

/// Ctrl+C와 Ctrl+Break를 서버 접속 루프가 감시하는 이벤트로 전달한다.
BOOL WINAPI on_console_event(DWORD event) {
    if (event == CTRL_C_EVENT || event == CTRL_BREAK_EVENT) {
        SetEvent(stop_event);
        return TRUE;
    }
    return FALSE;
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc > 2) {
            throw std::invalid_argument("Usage: iocp_server [port]");
        }
        const auto port = parse_port(argc == 2 ? argv[1] : "9000", true);
        Winsock winsock;
        stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!stop_event) {
            throw network_error("CreateEventW", GetLastError());
        }
        if (!SetConsoleCtrlHandler(on_console_event, TRUE)) {
            throw network_error("SetConsoleCtrlHandler", GetLastError());
        }
        {
            IocpServer server;
            server.run(port, stop_event);
        }
        std::cout << "Server stopped\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
