#define _GNU_SOURCE
#include <math.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#define ERR(source) (perror(source), fprintf(stderr, "%s:%d\n", __FILE__, __LINE__), exit(EXIT_FAILURE))

typedef struct args{
    pthread_t thread_id;
    int k;
    pthread_mutex_t* mx_increment;
    pthread_mutex_t* mx_result_cells;
    volatile int* processed_cells;
    float* task_array;
    float* result_array;
    unsigned int seed;
} args_t;

void usage(int argc, char** argv)
{
    fprintf(stderr, "USAGE: %s n k\n", argv[0]);
    fprintf(stderr, "n --> number of threads   k --> task array size\n");
    exit(EXIT_FAILURE);
}

void ms_sleep(unsigned int milli)
{
    time_t sec = (int)(milli / 1000);
    milli = milli - (sec * 1000);
    struct timespec ts = {0};
    ts.tv_sec = sec;
    ts.tv_nsec = milli * 1000000L;
    if (nanosleep(&ts, &ts))
        ERR("nanosleep");
}

void* thread_work(void* arguments){

    args_t* args = (args_t*)arguments;

    while(1){

        pthread_mutex_lock(args->mx_increment);
        if(*args->processed_cells == args->k){
            pthread_mutex_unlock(args->mx_increment);
            break;
        }
        pthread_mutex_unlock(args->mx_increment);

        int start_index = rand_r(&args->seed) % args->k;
        int did_work = 0;

        for(int i = 0; i < args->k; i++){

            int idx = (start_index + i) % args->k;

            pthread_mutex_lock(&args->mx_result_cells[idx]);

            if(args->result_array[idx] == 0.0f){

                float task = args->task_array[idx];
                float result = sqrt(task);
                args->result_array[idx] = result;

                printf("sqrt(%.2f) = %.2f\n", task, result);

                pthread_mutex_unlock(&args->mx_result_cells[idx]);

                ms_sleep(100);

                pthread_mutex_lock(args->mx_increment);

                (*args->processed_cells)++;

                pthread_mutex_unlock(args->mx_increment);

                did_work = 1;
                break;
            }

            pthread_mutex_unlock(&args->mx_result_cells[idx]);

        }

        if (!did_work) ms_sleep(100);

    }
    return NULL;
}

int main(int argc, char* argv[]){
    
    if(argc != 3){
        usage(argc, argv);
    }

    int n, k;
    n = atoi(argv[1]);
    k = atoi(argv[2]);

    args_t *args = calloc(n, sizeof(args_t));

    float* task_arr = calloc(k, sizeof(float));

    for(int i = 0; i < k; i++){
        task_arr[i] = rand() % 60 + 1;
    }

    float* result_arr = calloc(k, sizeof(float));

    volatile int processed_cells = 0;

    pthread_mutex_t increment;
    pthread_mutex_init(&increment, NULL);

    pthread_mutex_t* result_cells = calloc(k, sizeof(pthread_mutex_t));

    for(int i = 0; i < k; i++){
        pthread_mutex_init(&result_cells[i], NULL);
    }

    for(int i = 0; i < n; i++){
        args[i].task_array = task_arr;
        args[i].result_array = result_arr;
        args[i].seed = rand();
        args[i].processed_cells = &processed_cells;
        args[i].mx_increment = &increment;
        args[i].mx_result_cells = result_cells;
        args[i].k = k;
    }

    for(int i = 0; i < n; i++){
        if(pthread_create(&args[i].thread_id, NULL, thread_work, &args[i])) ERR("pthread_create");
    }

    for(int i = 0; i < n; i++){
        if(pthread_join(args[i].thread_id, NULL)) ERR("pthread_join");
    }

    printf("\n--- Final Results ---\n");
    for(int i = 0; i < k; i++) {
        printf("Index %d: input=%.2f result=%.2f\n", i, task_arr[i], result_arr[i]);
    }

    pthread_mutex_destroy(&increment);
    for(int i = 0; i < k; i++){
        pthread_mutex_destroy(&result_cells[i]);
    }
    free(task_arr);
    free(result_arr);
    free(result_cells);
    free(args);
}