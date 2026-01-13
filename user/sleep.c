#include "kernel/types.h"
#include "kernel/stat.h"
#include "user.h"

int main(int argc, char** argv){
    if(argc<2){
        printf("usage: please input <ticks>\n");
    }
    sleep(atoi(argv[1]));
    exit(0);
}