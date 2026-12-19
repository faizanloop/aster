/* SPDX-License-Identifier: GPL-2.0-only */
#include "kernel.h"
#include "monocypher.h"

/* Reserved kernel cache window, above Home (896 MiB) and below 1 GiB.
 * Hold it after enrollment: a low-memory unlock must not allocate pages. */
#define LOCK_REGION (928UL*1024*1024)
#define LOCK_BLOCKS (19U*1024)
#define LOCK_WORK ((size_t)LOCK_BLOCKS*1024)
static void *scratch;
static unsigned state, rejected;
static uint64_t next_attempt;
static uint8_t salt[16], verifier[32];

int session_locked(void){return state==SESSION_LOCKED;}

static int copy_secret(SessionSecret *pass,uint64_t addr){
    if(!copy_from_user(pass,addr,sizeof *pass))return ERR_POINTER;
    if(pass->length<SESSION_PASS_MIN || pass->length>SESSION_PASS_MAX)return ERR_SIZE;
    for(unsigned i=0;i<pass->length;i++)
        if((unsigned char)pass->bytes[i]<32 || (unsigned char)pass->bytes[i]>126)return ERR_SIZE;
    return 0;
}
static void derive(uint8_t output[32],const SessionSecret *pass){
    const crypto_argon2_config config={CRYPTO_ARGON2_ID,LOCK_BLOCKS,2,1};
    const crypto_argon2_inputs input={(const uint8_t *)pass->bytes,salt,pass->length,sizeof salt};
    crypto_argon2(output,32,scratch,config,input,crypto_argon2_no_extras);
    crypto_wipe(scratch,LOCK_WORK);
}

int64_t session_call(uint64_t operation,uint64_t user){
    if(current!=DESKTOP)return ERR_ACCESS;
    if(operation==SESSION_STATUS)return state;
    if(operation==SESSION_LOCK){
        if(state!=SESSION_ARMED)return ERR_ACCESS;
        if(service_running())return ERR_BUSY;
        state=SESSION_LOCKED;
        input_clear();
        logline("session: locked");
        return 0;
    }
    if(operation==SESSION_ENROLL){
        if(state!=SESSION_UNARMED)return ERR_ACCESS;
        if(service_running())return ERR_BUSY;
        SessionSecret pass={0};
        int rc=copy_secret(&pass,user);
        if(!rc && !random_bytes(salt,sizeof salt))rc=SESSION_NO_ENTROPY;
        if(!rc){
            scratch=cache_map(LOCK_REGION,LOCK_WORK);
            if(!scratch)rc=ERR_FULL;
        }
        if(!rc){
            derive(verifier,&pass);
            state=SESSION_LOCKED;
            input_clear();
            logline("session: locked");
        }else crypto_wipe(salt,sizeof salt);
        crypto_wipe(&pass,sizeof pass);
        return rc;
    }
    if(operation!=SESSION_UNLOCK || state!=SESSION_LOCKED)return ERR_ACCESS;
    if(sys.ticks<next_attempt)return SESSION_RETRY;
    SessionSecret pass={0};
    int rc=copy_secret(&pass,user);
    uint8_t trial[32]={0};
    if(!rc){
        derive(trial,&pass);
        if(crypto_verify32(trial,verifier))rc=SESSION_WRONG;
    }
    crypto_wipe(&pass,sizeof pass);
    crypto_wipe(trial,sizeof trial);
    if(rc){
        const unsigned shift=rejected<3?rejected++:3;
        next_attempt=sys.ticks+((2*HZ)<<shift);
        logline("session: unlock rejected");
        return SESSION_WRONG;
    }
    rejected=0;next_attempt=0;state=SESSION_ARMED;
    input_clear();
    logline("session: unlocked");
    return 0;
}
