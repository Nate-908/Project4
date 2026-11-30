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
#include <time.h>

#define PORT_NUM 10004

void error(const char *msg)
{
    perror(msg);
    exit(1);
}

typedef struct _ThreadArgs {
    int clisockfd;
} ThreadArgs;

const char* colors[12] = { "\033[31m", "\033[32m", "\033[33m", "\033[34m",
                           "\033[35m", "\033[36m", "\033[91m", "\033[92m",
                           "\033[93m", "\033[94m", "\033[95m", "\033[96m" };

int color_of[1024];

// generates the different colors
const char* get_color(int id)
{
    if (id < 0 || id >= 1024)
        id = 0;

    if (color_of[id] == 0) {

        int used[12] = { 0 };
        int unused[12];
        int count = 0;

        for (int i = 0; i < 1024; i++)
            if (color_of[i] != 0)
                used[color_of[i] - 1] = 1;

        for (int k = 0; k < 12; k++)
            if (!used[k])
                unused[count++] = k;

        color_of[id] = 1 + (count > 0 ? unused[rand() % count] : rand() % 12);
    }

    return colors[color_of[id] - 1];
}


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

        char* save;

        //assigns a different color based on the user 
        for (char* line = strtok_r(buffer, "\n", &save); line != NULL;
             line = strtok_r(NULL, "\n", &save)) {

            char* text;
            int id = strtol(line, &text, 10);

            if (text != line && *text == '|')
                printf("\n%s%s\033[0m\n", get_color(id), text + 1);
            else
                printf("\n%s\n", line);
        }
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
    }

    // Tell server we are done sending
    shutdown(sockfd, SHUT_WR);

    return NULL;
}

// connects user to the room they specify; if not specified, lists the current available rooms
int join_room(int* sockfd, struct sockaddr_in* serv_addr, char* arg, char* server)
{
    char reply[256];
    char input[64];
    char* request = (arg != NULL) ? arg : "list";

    while(1) {

        send(*sockfd, request, strlen(request), MSG_NOSIGNAL);

        int len = recv(*sockfd, reply, sizeof(reply) - 1, 0);

        if (len <= 0)
            error("ERROR reading from socket");

        reply[len] = '\0';

        if (strncmp(reply, "ROOM ", 5) == 0) {
            int room = atoi(reply + 5);
            printf("Connected to %s with %sroom number %d\n", server,
                   strstr(reply, "NEW") != NULL ? "new " : "", room);
            return room;
        }

        if (strncmp(reply, "ERROR ", 6) == 0) {

            printf("Server says: %s\n", reply + 6);

            if (arg != NULL)
                return -1;

            request = "list";
        }
        else {

            printf("Server says following options are available:\n");

            char* token = strtok(reply + 4, " :");

            while (token != NULL) {

                int number = atoi(token);

                token = strtok(NULL, " :");

                if (token == NULL)
                    break;

                int people = atoi(token);

                printf("Room %d: %d %s\n", number, people, people == 1 ? "person" : "people");

                token = strtok(NULL, " :");
            }

            printf("Choose the room number or type [new] to create a new room: ");

            if (fgets(input, sizeof(input), stdin) == NULL)
                return -1;

            input[strcspn(input, "\n")] = '\0';
            request = input;
        }

        close(*sockfd);
        *sockfd = socket(AF_INET, SOCK_STREAM, 0);

        if (*sockfd < 0 ||
            connect(*sockfd, (struct sockaddr*)serv_addr, sizeof(*serv_addr)) < 0)
            error("ERROR connecting");
    }
}


// --------------------------------------------------
// Main
// --------------------------------------------------

int main(int argc, char *argv[])
{
    if (argc < 2)
        error("Please specify hostname");

    srand(time(NULL) ^ getpid());

	
	char name[256];
	printf("Type your user name: "); 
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

    if (join_room(&sockfd, &serv_addr, argc > 2 ? argv[2] : NULL, argv[1]) < 0) {
        close(sockfd);
        return 1;
    }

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

