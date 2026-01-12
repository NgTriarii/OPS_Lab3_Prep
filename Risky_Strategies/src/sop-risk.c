#include "risk.h"
//#include <cstddef>
//#include <memory_resource>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


void usage(int argc, char** argv)
{
    fprintf(stderr, "USAGE: %s levelname.risk\n", argv[0]);
    exit(EXIT_FAILURE);
}

typedef struct player{
    pthread_t thread;
    char name;
    region_t *regions;
    int num_of_regions;
    unsigned int seed;
    volatile int *give_up;
    pthread_mutex_t *mx_print;
    pthread_mutex_t *mx_region;
} player_args_t;

typedef struct signal_thread{
    pthread_t thread;
    pthread_t thread_A;
    pthread_t thread_B;
    region_t *regions;
    volatile int *give_up_A;
    volatile int *give_up_B;
    sigset_t *mask;
    volatile int *SIGTERM_flag;
    pthread_mutex_t *mx_print;
    pthread_mutex_t *mx_region;
    unsigned int seed;
    int num_of_regions;
} sigthread_args_t;

void print_board(region_t *regions, pthread_mutex_t *print_mutex, int num_of_regions){
    pthread_mutex_lock(print_mutex);
        printf("--- Board State ---\n");
        for(int i = 0; i < num_of_regions; i++){
            printf("%d [%c] : ", i, regions[i].owner);
            for(int j = 0; j < regions[i].num_neighbors; j++){
                printf("%d", regions[i].neighbors[j]);
                if (j < regions[i].num_neighbors - 1) printf(";");
            }
            printf("\n");
        }
        printf("-------------------\n");
        pthread_mutex_unlock(print_mutex);
        ms_sleep(SHOW_MS);
}

void* player_thread(void* arguments){

    player_args_t* args = (player_args_t*)arguments;

    int frustration_count = 0;

    while(frustration_count < FRUSTRATION_LIMIT){

        int move_index = rand_r(&args->seed) % args->num_of_regions;

        region_t* target = &args->regions[move_index];

        int locks[MAX_NEIGHBORS + 1];
        int num_locks = 0;
        int target_added = 0;

        for(int i = 0; i < target->num_neighbors; i++){

            int neighbor = target->neighbors[i];
            
            if(!target_added && move_index < neighbor){
                locks[num_locks++] = move_index;
                target_added = 1;
            }
            
            locks[num_locks++] = neighbor;
        }

        if(!target_added){
            locks[num_locks++] = move_index;
        }

        for(int i=0; i<num_locks; i++){
            pthread_mutex_lock(&args->mx_region[locks[i]]);
        }

        int illegal_move = 1;

        if(target->owner == args->name){
            pthread_mutex_lock(args->mx_print);
            printf("[%c] Region %d already owned\n", args->name, move_index);
            pthread_mutex_unlock(args->mx_print);
            frustration_count++;
        }
        else {

            for(int i = 0; i < target->num_neighbors; i++){
                if(args->regions[target->neighbors[i]].owner == args->name){
                    illegal_move = 0;
                    break;
                }
            }

            if(illegal_move == 1){
                pthread_mutex_lock(args->mx_print);
                printf("[%c] Region %d chosen is not neighboring to owned territory\n", args->name, move_index);
                frustration_count++;
                pthread_mutex_unlock(args->mx_print);
            }
        }

        if(illegal_move == 0){

            ms_sleep(MOVE_MS);
            target->owner = args->name;

            frustration_count = 0;
            pthread_mutex_lock(args->mx_print);
            printf("[%c] Region %d taken\n", args->name, move_index);
            pthread_mutex_unlock(args->mx_print);
        }

        for(int i=0; i<num_locks; i++){
            pthread_mutex_unlock(&args->mx_region[locks[i]]);
        }

    }

    *args->give_up = 1;
    return NULL;
}

void* signal_thread(void* arguments){

    sigthread_args_t* args = (sigthread_args_t*)arguments;
    int signal;

    while(1){
        sigwait(args->mask, &signal);
        switch (signal) {
            case SIGINT:{
                int rand_region = rand_r(&args->seed) % args->num_of_regions;
                pthread_mutex_lock(&args->mx_region[rand_region]);
                if(args->regions[rand_region].owner != '-') {
                     args->regions[rand_region].owner = '-';
                }
                pthread_mutex_unlock(&args->mx_region[rand_region]);
                print_board(args->regions, args->mx_print, args->num_of_regions);
                break;
            }
            case SIGTERM:{
                pthread_cancel(args->thread_A);
                pthread_cancel(args->thread_B);
                *args->SIGTERM_flag = 1;

                //alternatively can just exit and print a message beforehand
                
                return NULL;
            }
        }
    }
    return NULL;
}


int main(int argc, char** argv) {

    if(argc != 2){
        usage(argc, argv);
    }

    if(argv[1] == NULL){
        usage(argc, argv);
    }

    srand(time(NULL));

    sigset_t mask, oldmask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGINT);
    sigaddset(&mask, SIGTERM);
    pthread_sigmask(SIG_BLOCK, &mask, &oldmask);

    volatile int sigterm_flag = 0;

    int num_of_regions = 0;
    region_t *regions = load_regions(argv[1], &num_of_regions);

    int random_start_A = rand() % num_of_regions;
    int random_start_B = rand() % num_of_regions;

    regions[random_start_A].owner = 'A';

    while(random_start_B == random_start_A){
        random_start_B = rand() % num_of_regions;
    }
    
    regions[random_start_B].owner = 'B';

    volatile int give_up_A = 0;
    volatile int give_up_B = 0;


    pthread_mutex_t print_mutex;
    pthread_mutex_init(&print_mutex, NULL);

    pthread_mutex_t *region_mutexes = calloc(num_of_regions, sizeof(pthread_mutex_t));
    if(region_mutexes == NULL){
        ERR("Calloc");
    }

    for(int i = 0; i < num_of_regions; i++){
        pthread_mutex_init(&region_mutexes[i], NULL);
    }

    player_args_t player_A;
    player_A.name = 'A';
    player_A.regions = regions;
    player_A.seed = rand();
    player_A.num_of_regions = num_of_regions;
    player_A.give_up = &give_up_A;
    player_A.mx_print = &print_mutex;
    player_A.mx_region = region_mutexes;

    player_args_t player_B;
    player_B.name = 'B';
    player_B.regions = regions;
    player_B.seed = rand();
    player_B.num_of_regions = num_of_regions;
    player_B.give_up = &give_up_B;
    player_B.mx_print = &print_mutex;
    player_B.mx_region = region_mutexes;

    if (pthread_create(&player_A.thread, NULL, player_thread, &player_A)) ERR("create");
    if (pthread_create(&player_B.thread, NULL, player_thread, &player_B)) ERR("create");

    sigthread_args_t sig_args = {0};
    sig_args.thread_A = player_A.thread;
    sig_args.thread_B = player_B.thread;
    sig_args.regions = regions;
    sig_args.give_up_A = &give_up_A;
    sig_args.give_up_B = &give_up_B;
    sig_args.mask = &mask;
    sig_args.mx_print = &print_mutex;
    sig_args.mx_region = region_mutexes;
    sig_args.seed = rand();
    sig_args.num_of_regions = num_of_regions;
    sig_args.SIGTERM_flag = &sigterm_flag;

    if (pthread_create(&sig_args.thread, NULL, signal_thread, &sig_args)) ERR("create sig");

    do{
        print_board(regions, &print_mutex, num_of_regions);
    }
    while((!give_up_A || !give_up_B) && !sigterm_flag);

    if (pthread_join(player_A.thread, NULL)) ERR("join");
    if (pthread_join(player_B.thread, NULL)) ERR("join");

    if(sigterm_flag == 0){
        print_board(regions, &print_mutex, num_of_regions);

        int points_A = 0;
        int points_B = 0;

        for(int i = 0; i < num_of_regions; i++){
            if(regions[i].owner == 'A'){
                points_A++;
            }
            else if(regions[i].owner == 'B') points_B++;
        }

        printf("Scores: A=%d, B=%d\n", points_A, points_B);
    }
    else printf("Robin Hood wins!\n");

    for(int i = 0; i < num_of_regions; i++){
        pthread_mutex_destroy(&region_mutexes[i]);
    }
    pthread_mutex_destroy(&print_mutex);

    free(regions);
    free(region_mutexes);

    return EXIT_SUCCESS;
}
