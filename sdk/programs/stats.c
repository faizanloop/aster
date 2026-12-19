/* SPDX-License-Identifier: GPL-2.0-only */
/* A freestanding kernel is not needed to build this program. It uses the
   hosted AMD64 ABI and ordinary C stdio, strtod and printf. */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
int main(int argc,char **argv){
    double mean=0,m2=0;
    int count=0;
    char input[80];
    for(int i=1;;i++){
        const char *token;
        if(argc>1){
            if(i>=argc)break;
            token=argv[i];
        }else{
            printf("Value %d (empty line to finish)? ",i);
            fflush(stdout);
            if(!fgets(input,sizeof input,stdin) || *input=='\n')break;
            token=input;
        }
        char *end;
        double value=strtod(token,&end);
        if(end==token || (*end && *end!='\n') || !isfinite(value)){
            fputs("Expected a finite number\n",stderr);
            return 1;
        }
        double delta=value-mean;
        mean+=delta / ++count;
        m2+=delta*(value-mean);
    }
    if(!count){puts("No data");return 0;}
    printf("Count = %d   Mean = %.5g   Std dev = %.5g\n",count,mean,sqrt(m2/count));
    return 0;
}
