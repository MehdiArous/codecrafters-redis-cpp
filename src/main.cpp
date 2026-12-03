#include <iostream>
#include <cstdlib>
#include <string>
#include <cstring>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <fcntl.h>
#include <sys/epoll.h>

constexpr int MAX_EVENTS = 64;

static int set_nonblock(int fd) {
  int flags = fcntl(fd, F_GETFL, 0);
  if (flags == -1) {
    return -1;
  }
  return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

int main(int argc, char **argv) {
  // Flush after every std::cout / std::cerr
  std::cout << std::unitbuf;
  std::cerr << std::unitbuf;
  
  int server_fd = socket(AF_INET, SOCK_STREAM, 0);
  if (server_fd < 0) {
   std::cerr << "Failed to create server socket\n";
   return 1;
  }
  
  // Since the tester restarts your program quite often, setting SO_REUSEADDR
  // ensures that we don't run into 'Address already in use' errors
  int reuse = 1;
  if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
    std::cerr << "setsockopt failed\n";
    return 1;
  }
  
  struct sockaddr_in server_addr;
  server_addr.sin_family = AF_INET;
  server_addr.sin_addr.s_addr = INADDR_ANY;
  server_addr.sin_port = htons(6379);
  
  if (bind(server_fd, (struct sockaddr *) &server_addr, sizeof(server_addr)) != 0) {
    std::cerr << "Failed to bind to port 6379\n";
    return 1;
  }
  
  int connection_backlog = 5;
  if (listen(server_fd, connection_backlog) != 0) {
    std::cerr << "listen failed\n";
    return 1;
  }

  if (set_nonblock(server_fd) < 0) {
    std::cerr << "set_nonblock(server_fd) failed\n";
    return 1;
  }

  int epfd = epoll_create1(0);

  struct epoll_event server_event;
  server_event.events = EPOLLIN;
  server_event.data.fd = server_fd;

  if (epoll_ctl(epfd, EPOLL_CTL_ADD, server_fd, &server_event) < 0) {
    std::cerr << "epoll_ctl() failed " << errno << "\n";
    return 1;
  }
  
  struct epoll_event events[MAX_EVENTS];

  while (true) {

    int nfds = epoll_wait(epfd, events, MAX_EVENTS, -1);
    if (nfds < 0) {
      if (errno == EINTR) continue;
      break;
    }

    for (int i=0; i<nfds; i++) {

      int fd = events[i].data.fd;
      if (fd == server_fd) {

        while (true) {
          
          struct sockaddr_in client_addr;
          int client_addr_len = sizeof(client_addr);
           
          int client_fd = accept(server_fd,
                                 (struct sockaddr *) &client_addr,
                                 (socklen_t *) &client_addr_len);
          
          if (client_fd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            if (errno == EINTR) continue;
            break;
          }

          if (set_nonblock(client_fd) < 0) {
            close(client_fd);
            continue;
          }

          struct epoll_event client_event{};
          client_event.events = EPOLLIN;
          client_event.data.fd = client_fd;
          
          if (epoll_ctl(epfd, EPOLL_CTL_ADD, client_fd, &client_event) < 0) {
            close(client_fd);
          }
        }
      } else if (events[i].events & EPOLLIN) {
        char buffer[1024];
        ssize_t bytes_received = recv(fd, buffer, sizeof(buffer), 0);
        if (bytes_received == 0) {
          close(fd);
        } else if (bytes_received < 0) {
          if (errno != EAGAIN && errno != EWOULDBLOCK) close(fd);
        } else {
          const char* response = "+PONG\r\n";
          send(fd, response, strlen(response), 0);
        }
      }
    }
  }
  
  close(epfd);
  close(server_fd);

  return 0;
}
