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
    int n;
    int* array;
    unsigned int seed;
    int slot_idx;
    volatile int* status;
    pthread_mutex_t* mx_arr;
    pthread_mutex_t* mx_thread_count;
} args_t;


void swap(int* a, int* b){
    int tmp = *a;
    *a = *b;
    *b = tmp;
}


void usage(int argc, char** argv)
{
    fprintf(stderr, "USAGE: %s n p\n", argv[0]);
    fprintf(stderr, "8 <= n <= 256 --> array size  8 <= p <= 16 --> number of threads\n");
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

void print_array(int* arr, int n){
    printf("Array State:\n[");
    for(int i = 0; i < n - 1; i++){
        printf("%d,", arr[i]);
    }
    printf("%d]\n", arr[n-1]);
}

void* thread_work(void* arguments){

    args_t* arg = (args_t*)arguments;

    int a = rand_r(&arg->seed) % (arg->n-1);
    int b = (rand_r(&arg->seed) % (arg->n - a - 1)) + a + 1;

     printf("Thread %lu is starting work\n", pthread_self());

    while(a != b && a < b){

        pthread_mutex_lock(&arg->mx_arr[a]);
        pthread_mutex_lock(&arg->mx_arr[b]);

        swap(&arg->array[a],&arg->array[b]);

        pthread_mutex_unlock(&arg->mx_arr[a]);
        pthread_mutex_unlock(&arg->mx_arr[b]);

        ms_sleep(5);

        a = a+1;
        b = b-1;
    }

    printf("Thread %lu finished work\n", pthread_self());

    pthread_mutex_lock(arg->mx_thread_count);
    arg->status[arg->slot_idx] = 2; 
    pthread_mutex_unlock(arg->mx_thread_count);

    free(arg);

    return NULL;
}

void* printer_thread(void* arguments){
    args_t* args = (args_t*) arguments;

    for(int i = 0; i < args->n; i++){
        pthread_mutex_lock(&args->mx_arr[i]);
    }
    print_array(args->array, args->n);
    for(int i = 0; i < args->n; i++){
        pthread_mutex_unlock(&args->mx_arr[i]);
    }
    free(args);
    return NULL;
}

int main(int argc, char* argv[]){

    if(argc != 3){
        usage(argc, argv);
    }

    int n = atoi(argv[1]);
    int threads = atoi(argv[2]);

    if(n < 8 || n > 256 || threads < 1 || threads > 16){
        usage(argc, argv);
    }

    sigset_t mask, oldmask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGUSR1);
    sigaddset(&mask, SIGUSR2);
    sigaddset(&mask, SIGINT);

    pthread_sigmask(SIG_BLOCK, &mask, &oldmask);

    srand(time(NULL));

    int* array = calloc(n, sizeof(int));

    for(int i = 0; i < n; i++){
        array[i] = i;
    }

    pthread_mutex_t* mx_arr = calloc(n, sizeof(pthread_mutex_t));

    for(int i = 0; i < n; i++){
        pthread_mutex_init(&mx_arr[i], NULL);
    }

    pthread_t* thread_ids = calloc(threads, sizeof(pthread_t));

    //Status: 0=Empty, 1=Working, 2=Finished
    volatile int* thread_status = calloc(threads, sizeof(int));

    int thread_count = 0;

    pthread_mutex_t mx_thread_count;
    pthread_mutex_init(&mx_thread_count, NULL);
    
    int shutdown = 0;

    while(!shutdown){
        int signal;     
        sigwait(&mask, &signal);
        switch (signal){
            case SIGUSR1:{

                pthread_mutex_lock(&mx_thread_count);

                for(int i=0; i<threads; i++){
                    if(thread_status[i] == 2){
                        pthread_join(thread_ids[i], NULL);
                        thread_status[i] = 0;
                        thread_count--;
                    }
                }

                if(thread_count >= threads){
                    pthread_mutex_unlock(&mx_thread_count);
                    printf("All threads busy, aborting request\n");
                    break;
                }
                
                int idx = -1;
                for(int i=0; i<threads; i++){
                    if(thread_status[i] == 0) { idx = i; break; }
                }

                thread_count++;
                thread_status[idx] = 1;
                
                pthread_mutex_unlock(&mx_thread_count);

                args_t* args = malloc(sizeof(args_t));
                if (!args) ERR("malloc");

                args->array = array;
                args->mx_arr = mx_arr;
                args->n = n;
                args->seed = rand();
                args->mx_thread_count = &mx_thread_count;
                args->slot_idx = idx; 
                args->status = thread_status;

                if(pthread_create(&thread_ids[idx], NULL, thread_work, args)) ERR("pthread_create");
                args->thread_id = thread_ids[idx];

                break;

            }
            case SIGUSR2:{

                pthread_attr_t threadAttr;
                if (pthread_attr_init(&threadAttr))
                    ERR("Couldn't create pthread_attr_t");
                if (pthread_attr_setdetachstate(&threadAttr, PTHREAD_CREATE_DETACHED))
                    ERR("Couldn't setdetachsatate on pthread_attr_t");

                args_t* args = malloc(sizeof(args_t));
                if (!args) ERR("malloc");

                args->array = array;
                args->mx_arr = mx_arr;
                args->n = n;
                args->seed = rand();

                if(pthread_create(&args->thread_id, &threadAttr, printer_thread, args)) ERR("pthread_create");

                pthread_attr_destroy(&threadAttr);

                break;
            }
            case SIGINT: {
                printf("\nSIGINT received\n");
                shutdown = 1;
                break;
            }
        }
    }

    for(int i=0; i<threads; i++){
        if(thread_status[i] != 0){
            pthread_join(thread_ids[i], NULL);
        }
    }

    free(thread_ids);
    free((void*)thread_status);
    free(array);
    for(int i = 0; i < n; i++){
        pthread_mutex_destroy(&mx_arr[i]);
    }
    free(mx_arr);

    pthread_mutex_destroy(&mx_thread_count);

    return 0;

}