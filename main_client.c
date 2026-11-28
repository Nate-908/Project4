
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <pthread.h>

#define PORT_NUM 10004

void error(const char *msg)
{
    perror(msg);
    exit(1);
}

typedef struct _ThreadArgs {
    int clisockfd;
} ThreadArgs;


// --------------------------------------------------
// Receive thread
// --------------------------------------------------

void* thread_main_recv(void* args)
{
    int sockfd = ((ThreadArgs*)args)->clisockfd;
    free(args);

    char buffer[512];
    int n;

    while (1) {

        n = recv(sockfd, buffer, sizeof(buffer) - 1, 0);

        if (n < 0) {

            if (errno == EINTR)
                continue;

            perror("ERROR recv() failed");
            break;
        }

        if (n == 0) {
            printf("\nServer disconnected.\n");
            break;
        }

        buffer[n] = '\0';

        printf("\n%s\n", buffer);
        fflush(stdout);
    }

    return NULL;
}


// --------------------------------------------------
// Send thread
// --------------------------------------------------

void* thread_main_send(void* args)
{
    int sockfd = ((ThreadArgs*)args)->clisockfd;
    free(args);

    char buffer[256];
    int n;

    while (1) {

        memset(buffer, 0, sizeof(buffer));

        if (fgets(buffer, sizeof(buffer), stdin) == NULL)
            break;

        // Empty line means disconnect
        if (strcmp(buffer, "\n") == 0)
            break;

        n = send(sockfd, buffer, strlen(buffer),
                 MSG_NOSIGNAL);

        if (n < 0) {

            if (errno == EINTR)
                continue;

            perror("ERROR writing to socket");
            break;
        }

        if (n == 0)
            break;

        printf("%d\n", n);
    }

    // Tell server we are done sending
    shutdown(sockfd, SHUT_WR);

    return NULL;
}


// --------------------------------------------------
// Main
// --------------------------------------------------

int main(int argc, char *argv[])
{
    if (argc < 2)
        error("Please specify hostname");

	
	char name[256];
	printf("Please Enter Username: ");
	fgets(name, sizeof(name), stdin);

    int sockfd = socket(AF_INET, SOCK_STREAM, 0);

    if (sockfd < 0)
        error("ERROR opening socket");

    struct sockaddr_in serv_addr;

    socklen_t slen = sizeof(serv_addr);

    memset((char*)&serv_addr, 0, sizeof(serv_addr));

    serv_addr.sin_family = AF_INET;
    serv_addr.sin_addr.s_addr = inet_addr(argv[1]);
    serv_addr.sin_port = htons(PORT_NUM);

    printf("Try connecting to %s...\n",
           inet_ntoa(serv_addr.sin_addr));

    int status = connect(sockfd,
                         (struct sockaddr*)&serv_addr,
                         slen);

    if (status < 0)
        error("ERROR connecting");

    printf("Connected to server!\n");

	int n;
	n = send(sockfd, name, strlen(name),
                 MSG_NOSIGNAL);

    pthread_t tid1;
    pthread_t tid2;

    ThreadArgs* args;

    // Start sending thread
    args = malloc(sizeof(ThreadArgs));

    if (args == NULL)
        error("ERROR allocating thread arguments");

    args->clisockfd = sockfd;

    if (pthread_create(&tid1, NULL,
                       thread_main_send, args) != 0) {

        free(args);
        error("ERROR creating send thread");
    }

    // Start receiving thread
    args = malloc(sizeof(ThreadArgs));

    if (args == NULL) {
        shutdown(sockfd, SHUT_RDWR);
        pthread_join(tid1, NULL);
        close(sockfd);
        error("ERROR allocating thread arguments");
    }

    args->clisockfd = sockfd;

    if (pthread_create(&tid2, NULL,
                       thread_main_recv, args) != 0) {

        free(args);
        shutdown(sockfd, SHUT_RDWR);
        pthread_join(tid1, NULL);
        close(sockfd);
        error("ERROR creating receive thread");
    }

    // Wait for sender to finish
    pthread_join(tid1, NULL);

    // Stop receiving and close socket
    shutdown(sockfd, SHUT_RDWR);

	pthread_join(tid2, NULL);

    close(sockfd);

    return 0;
}
