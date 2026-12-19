/* SPDX-License-Identifier: GPL-2.0-only */
#include "aster.h"
int app_main(void){
    const char *s=aster_args();
    unsigned words=0,letters=0,longest=0,run=0;
    for(;*s;s++){
        int lower=*s|32;
        if(lower>='a' && lower<='z'){
            if(!run)words++;
            letters++;
            if(++run>longest)longest=run;
        }else run=0;
    }
    aster_text("Words = ");aster_uint(words);
    aster_text("   Letters = ");aster_uint(letters);
    aster_text("   Longest = ");aster_uint(longest);
    return 0;
}
