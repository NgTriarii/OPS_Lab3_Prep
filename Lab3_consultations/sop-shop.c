#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define ERR(source) (perror(source), fprintf(stderr, "%s:%d\n", __FILE__, __LINE__), exit(EXIT_FAILURE))

#define SWAP(x, y)         \
    do                     \
    {                      \
        typeof(x) __x = x; \
        typeof(y) __y = y; \
        x = __y;           \
        y = __x;           \
    } while (0)


typedef struct employee{
    volatile int* SIGINT_flag;
    pthread_t thread;
    int* shelves;
    pthread_mutex_t* shelf_mutexes;
    int products;
    int id;   
    unsigned int seed;
    int cancel_flag;
} employee_t;


//SIGINT_flag must either be volatile in order to not be optimized or be locked with a mutex
typedef struct signal_thread {
    volatile int* SIGINT_flag;
    sigset_t* mask;
    pthread_t thread;
    pthread_mutex_t* shelf_mutexes;
    int products;
    int* shelves;
    int employees;
    employee_t* worker_threads;
    unsigned int seed;
    int active_workers;
} sigthread_args_t;

void usage(int argc, char* argv[])
{
    printf("%s N M\n", argv[0]);
    printf("\t8 <= N <= 256 - number of products\n");
    printf("\t1 <= M <= 16 - number of workers\n");
    exit(EXIT_FAILURE);
}

void shuffle(int* shop, int n)
{
    for (int i = n - 1; i > 0; i--)
    {
        int j = rand() % (i + 1);
        SWAP(shop[i], shop[j]);
    }
}

void print_shop(int* shop, int n)
{
    for (int i = 0; i < n; i++)
        printf("%3d ", shop[i]);
    printf("\n");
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

void release_mutex(void* mutex) {
    pthread_mutex_unlock(mutex);
}


void* signal_thread(void* sig_args){

    alarm(1);
    sigthread_args_t* args = (sigthread_args_t*)sig_args;
    int signal;

    while(*args->SIGINT_flag != 1){
        sigwait(args->mask, &signal);
        switch(signal){
            case SIGINT:
            {
                *(args->SIGINT_flag) = 1;
                return NULL;
            }
            case SIGALRM:
            {
                for(int i = 0; i < args->products; i++){
                    pthread_mutex_lock(&args->shelf_mutexes[i]);
                }
                print_shop(args->shelves, args->products);
                for(int i =  0; i<args->products; i++){
                    pthread_mutex_unlock(&args->shelf_mutexes[i]);
                }
                alarm(1);
                break;
            }
            case SIGUSR1:
            {
                for(int i = 0; i < args->products; i++){
                    pthread_mutex_lock(&args->shelf_mutexes[i]);
                }
                shuffle(args->shelves, args->products);
                for(int i =  0; i<args->products; i++){
                    pthread_mutex_unlock(&args->shelf_mutexes[i]);
                }
                break;
            }
            case SIGUSR2:
            {
                int start_index = rand_r(&(args->seed)) % args->employees;
                
                for(int i = 0; i < args->employees; i++){

                    int index = (start_index + i) % args->employees;

                    if(args->worker_threads[index].cancel_flag == 0){

                        args->worker_threads[index].cancel_flag = 1;
                        printf("Worker %d cancelled\n", args->worker_threads[index].id);
                        pthread_cancel(args->worker_threads[index].thread);
                        args->active_workers--;

                        if(args->active_workers == 0){
                            printf("All workers have been cancelled\n");
                            *(args->SIGINT_flag) = 1;
                            return NULL;
                        }
                        break;
                    }
                }
                break;
            }
            default:
                printf("Unexpected signal: %d\n", signal);
        }
    }

    return NULL;
}


void* employee_work(void* args){
    employee_t* worker = (employee_t*) args;
    printf("Worker %d: Reporting for the night shift!\n", worker->id);
    while(*worker->SIGINT_flag != 1){
        int x, y;
        x = rand_r(&(worker->seed)) % worker->products;
        y = rand_r(&(worker->seed)) % worker->products;

        while(x == y){
            y = rand_r(&(worker->seed)) % worker->products;
        }

        if(x > y){
            SWAP(x, y);
        }

        ms_sleep(100);

        pthread_mutex_lock(&worker->shelf_mutexes[x]);
        pthread_mutex_lock(&worker->shelf_mutexes[y]);

        pthread_cleanup_push(release_mutex, (void*)&worker->shelf_mutexes[x]);
        pthread_cleanup_push(release_mutex, (void*)&worker->shelf_mutexes[y]);

        if(worker->shelves[x] > worker->shelves[y]){
            SWAP(worker->shelves[x], worker->shelves[y]);
        }
        ms_sleep(50);

        pthread_cleanup_pop(1);
        pthread_cleanup_pop(1);

        
    }
    return NULL;
}

int main(int argc, char* argv[]) {

    if(argc != 3){
        usage(argc, argv);
    }

    int products, employees;
    
    products = atoi(argv[1]);
    if(products > 256 || products < 8){
        usage(argc, argv);
    }

    employees = atoi(argv[2]);
    if(employees < 1 || employees > 16){
        usage(argc, argv);
    }
    
    srand(time(NULL));

    sigset_t mask, oldmask;
    sigemptyset(&mask);
    sigaddset(&mask, SIGINT);
    sigaddset(&mask, SIGALRM);
    sigaddset(&mask, SIGUSR1);
    sigaddset(&mask, SIGUSR2);
    pthread_sigmask(SIG_BLOCK, &mask, &oldmask);

    volatile int sigint_flag = 0;

    employee_t *employees_arr = malloc(sizeof(employee_t)*employees);
    if(employees_arr == NULL){
        ERR("malloc");
    }

    int* _shelves = malloc(sizeof(int) * products);
    if(_shelves == NULL){
        ERR("malloc");
    }
    pthread_mutex_t* _shelf_mutexes = malloc(sizeof(pthread_mutex_t) * products);
    if(_shelf_mutexes == NULL){
        ERR("malloc");
    }

    for(int i = 0; i < products; i++){
        _shelves[i] = i + 1;
        if(pthread_mutex_init(&_shelf_mutexes[i], NULL)){
            ERR("pthread_mutex_init");
        }
    }
    shuffle(_shelves, products);

    for(int i = 0; i < employees; i++){
        employees_arr[i].id = i;
        employees_arr[i].seed = rand();
        employees_arr[i].shelves = _shelves;          
        employees_arr[i].shelf_mutexes = _shelf_mutexes;
        employees_arr[i].products = products;
        employees_arr[i].SIGINT_flag = &sigint_flag;
        employees_arr[i].cancel_flag = 0;
    }

    print_shop(_shelves, products);

    for(int i = 0; i < employees; i++){
        pthread_create(&employees_arr[i].thread, NULL, employee_work, &employees_arr[i]);
    }

    sigthread_args_t sig_args;

    sig_args.mask = &mask;
    sig_args.SIGINT_flag = &sigint_flag; 
    sig_args.products = products;
    sig_args.shelf_mutexes = _shelf_mutexes;
    sig_args.shelves = _shelves;
    sig_args.employees = employees;
    sig_args.worker_threads = employees_arr;
    sig_args.seed = rand();
    sig_args.active_workers = employees;

    pthread_create(&sig_args.thread, NULL,signal_thread, &sig_args); 

    for(int i = 0; i < employees; i++){
        pthread_join(employees_arr[i].thread, NULL);
    }
    pthread_join(sig_args.thread, NULL);

    print_shop(_shelves, products);

    free(employees_arr);

    for(int i = 0; i < products; i++) {
        pthread_mutex_destroy(&_shelf_mutexes[i]);
    }

    free(_shelf_mutexes);
    free(_shelves);
}
