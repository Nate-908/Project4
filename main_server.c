#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <pthread.h>

#define PORT_NUM 10004
#define MAX_ROOMS 10

int num_connections = 0;
int rooms[MAX_ROOMS + 1];

// Mutex to protect shared client list
pthread_mutex_t clients_mutex = PTHREAD_MUTEX_INITIALIZER;

typedef struct _USR {
    int clisockfd;
	char name[256];
    int room;
    struct _USR* next;
} USR;

USR *head = NULL;
USR *tail = NULL;

void error(const char *msg)
{
    perror(msg);
    exit(1);
}


// --------------------------------------------------
// Add client to linked list
// --------------------------------------------------

void add_tail(int newclisockfd, char* name, int room)
{
    USR* newNode = malloc(sizeof(USR));

    if (newNode == NULL)
        error("ERROR allocating client");

    newNode->clisockfd = newclisockfd;
    newNode->next = NULL;

    pthread_mutex_lock(&clients_mutex);

    if (head == NULL) {
        head = newNode;
        tail = newNode;
    }
    else {
        tail->next = newNode;
        tail = newNode;
    }
	strcpy(newNode->name, name);
    newNode->room = room;

    num_connections++;

    pthread_mutex_unlock(&clients_mutex);
}


// --------------------------------------------------
// Remove client from linked list
// --------------------------------------------------

void rmClient(int targetfd)
{
    pthread_mutex_lock(&clients_mutex);

    USR* ptr1 = head;
    USR* ptr2 = NULL;

    while (ptr1 != NULL) {

        if (ptr1->clisockfd == targetfd) {

            if (ptr2 == NULL)
                head = ptr1->next;
            else
                ptr2->next = ptr1->next;

            if (ptr1 == tail)
                tail = ptr2;

            rooms[ptr1->room]--;
            free(ptr1);
            num_connections--;

            break;
        }

        ptr2 = ptr1;
        ptr1 = ptr1->next;
    }

    pthread_mutex_unlock(&clients_mutex);
}


// --------------------------------------------------
// Send entire message
// --------------------------------------------------

int send_all(int sockfd, const char* message, size_t length)
{
    size_t total = 0;

    while (total < length) {

        ssize_t n = send(sockfd, message + total,
                         length - total, MSG_NOSIGNAL);

        if (n < 0) {
            if (errno == EINTR)
                continue;

            return -1;
        }

        if (n == 0)
            return -1;

        total += n;
    }

    return 0;
}


// --------------------------------------------------
// Broadcast message
// --------------------------------------------------

void broadcast(int fromfd, char* name, char* message, int type)   
{
    struct sockaddr_in cliaddr;
    socklen_t clen = sizeof(cliaddr);

    if (getpeername(fromfd,
                    (struct sockaddr*)&cliaddr,
                    &clen) < 0)
        return;

    char ip[INET_ADDRSTRLEN];

    if (inet_ntop(AF_INET, &cliaddr.sin_addr,
                  ip, sizeof(ip)) == NULL)
        return;

    char buffer[512];
	
	int nmsg;
	if (type == 0) {
		nmsg = snprintf(buffer, sizeof(buffer),
                        "%d|%s (%s) joined the chat room!\n", fromfd, name, ip);
	}
	else if (type == 1) {
    nmsg = snprintf(buffer, sizeof(buffer),
                        "%d|[%s (%s)] %s\n", fromfd, name, ip, message);
	}

    //message when user leaves the room
	else if (type == 2) {   
		nmsg = snprintf(buffer, sizeof(buffer), 
                        "%d|%s (%s) left the room!\n", fromfd, name, ip);
	}   

    if (nmsg < 0 || (size_t)nmsg >= sizeof(buffer))
        return;

    pthread_mutex_lock(&clients_mutex);

    USR* cur = head;
    int room = 0;

    //finds the message sender's room number
    for (USR* u = head; u != NULL; u = u->next)
        if (u->clisockfd == fromfd)
            room = u->room;

    while (cur != NULL) {

        if (cur->room == room && (cur->clisockfd != fromfd || type == 0)) {

            if (send_all(cur->clisockfd, buffer,
                         (size_t)nmsg) < 0) {

                // Wake the recipient thread so it can
                // clean up its own socket.
                shutdown(cur->clisockfd, SHUT_RDWR);
            }
        }

        cur = cur->next;
    }

    pthread_mutex_unlock(&clients_mutex);
}


// --------------------------------------------------
// Thread arguments
// --------------------------------------------------

typedef struct _ThreadArgs {
    int clisockfd;
	char name[256];
} ThreadArgs;


// --------------------------------------------------
// Print connected clients
// --------------------------------------------------

void print_clients(void)
{
    pthread_mutex_lock(&clients_mutex);

    printf("There are currently %d clients connected:\n",
           num_connections);

    USR* cur = head;
    int i = 1;

    while (cur != NULL) {

        struct sockaddr_in cliaddr;
        socklen_t c_len = sizeof(cliaddr);

        if (getpeername(cur->clisockfd,
                        (struct sockaddr*)&cliaddr,
                        &c_len) == 0) {

            char ip[INET_ADDRSTRLEN];

            if (inet_ntop(AF_INET, &cliaddr.sin_addr,
                          ip, sizeof(ip)) != NULL)
                printf("Client %d IP: %s, Socket: %d, Name: %s\n", i, ip, cur->clisockfd, cur->name);
        }

        cur = cur->next;
        i++;
    }

    fflush(stdout);

    pthread_mutex_unlock(&clients_mutex);
}


//assigns users to the room they specify; returns an error messasge if room does not exist
int assign_room(int clisockfd)
{
    char msg[64];
    char answer[256];
    int picked = -1;

    ssize_t len = recv(clisockfd, msg, sizeof(msg) - 1, 0);

    if (len <= 0)
        return -1;

    msg[len] = '\0';

    char* newline = strchr(msg, '\n');

    if (newline != NULL)
        *newline = '\0';

    pthread_mutex_lock(&clients_mutex);

    int open_rooms = 0;

    for (int i = 1; i <= MAX_ROOMS; i++)
        if (rooms[i] > 0)
            open_rooms++;

    if (strcmp(msg, "list") == 0 && open_rooms > 0) {

        strcpy(answer, "LIST");

        for (int i = 1; i <= MAX_ROOMS; i++)
            if (rooms[i] > 0)
                sprintf(answer + strlen(answer), " %d:%d", i, rooms[i]);
    }
    else if (strcmp(msg, "list") == 0 || strcmp(msg, "new") == 0) {

        int i = 1;

        while (i <= MAX_ROOMS && rooms[i] > 0)
            i++;

        if (i > MAX_ROOMS) {
            strcpy(answer, "ERROR No more rooms can be opened.");
        }
        else {
            picked = i;
            sprintf(answer, "ROOM %d NEW", picked);
        }
    }
    else {

        char* end;
        long num = strtol(msg, &end, 10);

        if (msg[0] != '\0' && *end == '\0' && num >= 1 && num <= MAX_ROOMS && rooms[num] > 0) {
            picked = (int)num;
            sprintf(answer, "ROOM %d JOINED", picked);
        }
        else {
            sprintf(answer, "ERROR Room %s does not exist.", msg);
        }
    }

    if (picked > 0)
        rooms[picked]++;

    pthread_mutex_unlock(&clients_mutex);

    send_all(clisockfd, answer, strlen(answer));

    return picked;
}


// --------------------------------------------------
// Client thread
// --------------------------------------------------

void* thread_main(void* args)
{
    pthread_detach(pthread_self());

    int clisockfd = ((ThreadArgs*)args)->clisockfd;
	char name[256];
	strcpy(name, ((ThreadArgs*)args)->name);
	broadcast(clisockfd, name, "", 0);   
    free(args);

    char buffer[256];
    ssize_t nrcv;

    while (1) {

        nrcv = recv(clisockfd, buffer,
                    sizeof(buffer) - 1, 0);

        if (nrcv < 0) {

            if (errno == EINTR)
                continue;

            perror("ERROR recv() failed");
            break;
        }

        if (nrcv == 0) {
            printf("Client disconnected: socket %d\n",
                   clisockfd);
            break;
        }

        // Null terminate received message
        buffer[nrcv] = '\0';

        // Broadcast to everyone except sender
        broadcast(clisockfd, name, buffer, 1);   
    }

    broadcast(clisockfd, name, "", 2);   

    rmClient(clisockfd);

    close(clisockfd);

    print_clients();

    return NULL;
}


// --------------------------------------------------
// Main
// --------------------------------------------------

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;

    int sockfd = socket(AF_INET, SOCK_STREAM, 0);

    if (sockfd < 0)
        error("ERROR opening socket");

    int opt = 1;

    setsockopt(sockfd, SOL_SOCKET, SO_REUSEADDR,
               &opt, sizeof(opt));

    struct sockaddr_in serv_addr;

    socklen_t slen = sizeof(serv_addr);

    memset((char*)&serv_addr, 0, sizeof(serv_addr));

    serv_addr.sin_family = AF_INET;
    serv_addr.sin_addr.s_addr = INADDR_ANY;
    serv_addr.sin_port = htons(PORT_NUM);

    int status = bind(sockfd,
                      (struct sockaddr*)&serv_addr,
                      slen);

    if (status < 0)
        error("ERROR on binding");

    if (listen(sockfd, 5) < 0)
        error("ERROR on listen");

    while (1) {

        struct sockaddr_in cli_addr;
        socklen_t clen = sizeof(cli_addr);

        int newsockfd = accept(sockfd,
                               (struct sockaddr*)&cli_addr,
                               &clen);

        if (newsockfd < 0) {

            if (errno == EINTR)
                continue;

            perror("ERROR on accept");
            continue;
        }

        int room = assign_room(newsockfd);

        if (room < 0) {
            close(newsockfd);
            continue;
        }

        printf("Connected: %s\n",
               inet_ntoa(cli_addr.sin_addr));
			
		char name[256];
		ssize_t nrcv;
		nrcv = recv(newsockfd, name, sizeof(name), 0);
		name[nrcv-1] = '\0';

        add_tail(newsockfd, name, room);

        ThreadArgs* args = malloc(sizeof(ThreadArgs));

        if (args == NULL) {
            perror("ERROR creating thread argument");
            rmClient(newsockfd);
            close(newsockfd);
            continue;
        }
		
		
        args->clisockfd = newsockfd;
		strcpy(args->name, name);
		

        pthread_t tid;

        if (pthread_create(&tid, NULL,
                           thread_main, (void*)args) != 0) {

            fprintf(stderr, "ERROR creating a new thread\n");

            free(args);
            rmClient(newsockfd);
            close(newsockfd);
            continue;
        }

        print_clients();
    }

    close(sockfd);

    return 0;
}

