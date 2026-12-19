/* SPDX-License-Identifier: GPL-2.0-only */
#include "syntax.h"

/* The lexer is for painting, bracket navigation and suggestions only.
   Source is kept byte-for-byte for the actual compiler or interpreter. */
const char *file_suffix(int mode) {
    switch(mode){
    case APP_PY:return "mpy";
    case APP_CPYTHON:return "py";
    case APP_CC:case APP_GCC:return "c";
    case APP_CXX:return "cpp";
    case APP_RS:return "rs";
    case APP_JS:return "js";
    case APP_JSX:return "jsx";
    case APP_TS:return "ts";
    case APP_TSX:return "tsx";
    case APP_JAVA:return "java";
    default:return "txt";
    }
}

const char *language_words(int mode) {
    switch(mode) {
    case APP_CPYTHON:case APP_PY:
        return "and as assert async await break case class continue def del elif else except False "
               "finally for from global if import in is lambda match None nonlocal not or pass "
               "raise return True try while with yield";
    case APP_RS:
        return "as async await break const continue crate dyn else enum extern false fn for if impl "
               "in let loop match mod move mut pub ref return self Self static struct super trait "
               "true type unsafe use where while";
    case APP_CXX:
        return "alignas auto break case catch class constexpr const constexpr consteval "
               "constinit continue co_await co_return co_yield default delete do else enum "
               "explicit export extern false final for friend if inline namespace new noexcept "
               "nullptr operator override private protected public requires return sizeof static "
               "static_cast struct switch template this throw true try typedef typename union using "
               "virtual volatile while";
    case APP_JAVA:
        return "abstract assert break case catch class const continue default do else enum extends "
               "false final finally for if implements import instanceof interface native new null "
               "package private protected public return static strictfp super switch synchronized "
               "this throw throws transient true try volatile while";
    case APP_TS:case APP_TSX:
        return "as async await break case catch class const continue declare default delete do "
               "else enum export extends false finally for from function if import in instanceof "
               "interface keyof let namespace never new null number of private protected public "
               "readonly return static string super switch this throw true try type typeof undefined "
               "unknown var void while with yield";
    case APP_JS:case APP_JSX:
        return "as async await break case catch class const continue debugger default delete do "
               "else export extends false finally for from function if import in instanceof let "
               "new null of return static super switch this throw true try typeof undefined var "
               "void while with yield";
    case APP_CC:case APP_GCC:
        return "auto break case const continue default do else enum extern for goto if inline "
               "register restrict return sizeof static struct switch typedef union volatile while";
    default:return "";
    }
}

static int digit(char c){return c>='0' && c<='9';}
int identifier(char c){
    return (c>='a' && c<='z') || (c>='A' && c<='Z') || c=='_' || digit(c);
}
static int is_word(const char *p,int n,const char *list){
    while(*list){
        const char *start=list;
        while(*list && *list!=' ')list++;
        if((int)(list-start)==n && !memcmp(start,p,n))return 1;
        if(*list)list++;
    }
    return 0;
}
static int one_of(char c,const char *choices){
    for(;*choices;choices++)if(*choices==c)return 1;
    return 0;
}
void tokenize(const char *s,int mode,uint8_t *types){
    const char *words=language_words(mode);
    int py=mode==APP_PY || mode==APP_CPYTHON;
    int js=mode==APP_JS || mode==APP_JSX || mode==APP_TS || mode==APP_TSX;
    if(mode==TEXT_MODE){memset(types,0,strlen(s)+1);return;}
    int i=0;
    while(s[i]){
        int p=i;
        char c=s[i++];
        int kind=NORMAL_TEXT;
        if((py && c=='#') || (!py && c=='/' && s[i]=='/')){
            while(s[i] && s[i]!='\n')i++;
            kind=COMMENT;
        }else if(!py && c=='/' && s[i]=='*'){
            i++;
            while(s[i] && !(s[i]=='*' && s[i+1]=='/'))i++;
            if(s[i])i+=2;
            kind=COMMENT;
        }else if(!py && (c=='#' || c=='@')){
            while(identifier(s[i]))i++;
            kind=DIRECTIVE;
        }else if(c==34 || (c==39 && !(mode==APP_RS && identifier(s[i]) && s[i+1]!=39))
                         || (js && c==96)){
            int triple=py && s[i]==c && s[i+1]==c;
            if(triple)i+=2;
            while(s[i]){
                if(s[i]=='\\' && s[i+1]){i+=2;continue;}
                if(!triple && c!=96 && s[i]=='\n')break;
                if(s[i++]==c){
                    if(!triple)break;
                    if(s[i]==c && s[i+1]==c){i+=2;break;}
                }
            }
            kind=LITERAL;
        }else if(digit(c)){
            while(identifier(s[i]) || s[i]=='.')i++;
            kind=NUMBER;
        }else if(identifier(c) || (js && c=='$')){
            while(identifier(s[i]) || (js && s[i]=='$'))i++;
            if(is_word(s+p,i-p,words))kind=KEYWORD;
            else if(s[i]=='(' || (mode==APP_RS && s[i]=='!'))kind=CALL;
            else if((c>='A' && c<='Z') || is_word(s+p,i-p,
                    "int char short bool float long double byte void str string enum unsigned "
                    "signed size_t i8 i16 i32 i64 u8 u16 u32 u64 usize f32 f64"))kind=TYPE;
        }else if(one_of(c,"{}[]()"))kind=PUNCT;
        memset(types+p,kind,i-p);
    }
    types[i]=NORMAL_TEXT;
}

int matching_pair(const char *s,const uint8_t *types,int n,int at){
    if(at<0 || at>=n || types[at]!=PUNCT)return -1;
    const char *brackets="(){}[]";
    int k=0;
    while(brackets[k] && brackets[k]!=s[at])k++;
    if(!brackets[k])return -1;
    int step=(k&1)?-1:1,depth=1;
    for(int i=at+step;i>=0 && i<n;i+=step){
        if(types[i]!=PUNCT)continue;
        if(s[i]==s[at])depth++;
        if(s[i]==brackets[k^1] && !--depth)return i;
    }
    return -1;
}
Color token_color(int type,int dark_mode){
    static const Color light[]={0x12213a,0x6741b9,0x087252,0xad4618,0x62768b,0x1356bc,0x9c2a73,0x006d80,0x526881};
    static const Color night[]={0xf0f6ff,0xc8a4ff,0x7fe1c2,0xffbd87,0x9bacc9,0x85bcff,0xfaaed4,0x8fe5ee,0xcbd7ee};
    return dark_mode?night[type]:light[type];
}
