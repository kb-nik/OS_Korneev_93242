#define _POSIX_C_SOURCE 200809L

#include <arpa/inet.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

static volatile sig_atomic_t was_sighup = 0;

static void sighup_handler(int sig)
{
    (void)sig;
    was_sighup = 1;
}

int main(void)
{
    // Блокировка сигнала
    sigset_t blocked_mask, original_mask, wait_mask;

    sigemptyset(&blocked_mask);
    sigaddset(&blocked_mask, SIGHUP);

    if (sigprocmask(SIG_BLOCK, &blocked_mask, &original_mask) == -1) {
        perror("sigprocmask");
        return EXIT_FAILURE;
    }

    // Регистрация обработчика
    struct sigaction action = {0};
    action.sa_handler = sighup_handler;
    sigemptyset(&action.sa_mask);

    if (sigaction(SIGHUP, &action, NULL) == -1) {
        perror("sigaction");
        return EXIT_FAILURE;
    }

    wait_mask = original_mask;
    sigdelset(&wait_mask, SIGHUP);

    // Создание серверного сокета
    int server_fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);

    if (server_fd == -1) {
        perror("socket");
        return EXIT_FAILURE;
    }

    if (server_fd >= FD_SETSIZE) {
        close(server_fd);
        return EXIT_FAILURE;
    }

    int opt = 1;

    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR,
                   &opt, sizeof(opt)) == -1) {
        perror("setsockopt");
        close(server_fd);
        return EXIT_FAILURE;
    }

    struct sockaddr_in address = {0};

    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(12345);

    if (bind(server_fd, (struct sockaddr *)&address,
             sizeof(address)) == -1 ||
        listen(server_fd, 16) == -1) {
        perror("bind/listen");
        close(server_fd);
        return EXIT_FAILURE;
    }

    int client_fd = -1;
    char buffer[1024];

    printf("Сервер запущен. Порт 12345, PID %ld\n", (long)getpid());

    // Основной цикл
    while (1) {
        fd_set read_fds;

        FD_ZERO(&read_fds);
        FD_SET(server_fd, &read_fds);

        if (client_fd != -1)
            FD_SET(client_fd, &read_fds);

        int max_fd = server_fd;

        if (client_fd > max_fd)
            max_fd = client_fd;

        int result = pselect(max_fd + 1, &read_fds,
                             NULL, NULL, NULL, &wait_mask);

        if (result == -1 && errno != EINTR) {
            perror("pselect");
            break;
        }

        // Обработка сигнала
        if (was_sighup) {
            puts("Получен SIGHUP");
            was_sighup = 0;
        }

        if (result == -1)
            continue;

        // Новое подключение
        if (FD_ISSET(server_fd, &read_fds)) {
            int fd = accept(server_fd, NULL, NULL);

            if (fd == -1) {
                if (errno != EAGAIN && errno != EWOULDBLOCK &&
                    errno != EINTR)
                    perror("accept");
            } else {
                puts("Новое подключение");

                if (client_fd == -1 && fd < FD_SETSIZE)
                    client_fd = fd;
                else {
                    close(fd);
                    puts("Подключение закрыто");
                }
            }
        }

        // Получение данных
        if (client_fd != -1 && FD_ISSET(client_fd, &read_fds)) {
            ssize_t n = recv(client_fd, buffer,
                             sizeof(buffer), MSG_DONTWAIT);

            if (n > 0)
                printf("Получено байтов: %zd\n", n);
            else if (n == 0) {
                puts("Клиент отключился");
                close(client_fd);
                client_fd = -1;
            } else if (errno != EAGAIN && errno != EWOULDBLOCK &&
                       errno != EINTR) {
                perror("recv");
                close(client_fd);
                client_fd = -1;
            }
        }
    }

    if (client_fd != -1)
        close(client_fd);

    close(server_fd);
    sigprocmask(SIG_SETMASK, &original_mask, NULL);

    return EXIT_FAILURE;
}
