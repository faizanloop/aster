/* SPDX-License-Identifier: GPL-2.0-only */
#include "webdoc.h"

static int ws(unsigned char c) { return c==' ' || c=='\r' || c=='\n' || c=='\t'; }
static unsigned lower(unsigned c) { return c>='A' && c<='Z' ? c+32 : c; }
static int match(const char *p, const char *e, const char *word) {
    while (p<e && *word && lower((unsigned char)*p)==(unsigned char)*word) { ++p; ++word; }
    return !*word && p==e;
}
static int prefix(const char *p, const char *e, const char *word) {
    while (p<e && *word && lower((unsigned char)*p)==(unsigned char)*word) { ++p; ++word; }
    return !*word;
}
static const char *until(const char *p, const char *e, char c) {
    while (p<e && *p!=c) ++p;
    return p;
}
static const char *find(const char *p,const char *e,const char *word) {
    while(p<e && !prefix(p,e,word))++p;
    return p;
}
static void trim(const char **p, const char **e) {
    while (*p<*e && ws(**p)) ++*p;
    while (*p<*e && ws((*e)[-1])) --*e;
}
static int hex(unsigned c) {
    c=lower(c);
    return c>='0' && c<='9' ? (int)c-'0' : c>='a' && c<='f' ? (int)c-'a'+10 : -1;
}
static int color(const char *p,const char *e,uint32_t *out) {
    if(e-p!=7 || *p++!='#')return 0;
    uint32_t value=0;
    for(;p<e;p++){
        int digit=hex((unsigned char)*p);
        if(digit<0)return 0;
        value=(value<<4)|(uint32_t)digit;
    }
    *out=value;
    return 1;
}
static int length_px(const char *p,const char *e,unsigned *out){
    unsigned n=0,digits=0;
    while(p<e && *p>='0' && *p<='9'){
        if(++digits>2)return 0;
        n=n*10+(unsigned)(*p++-'0');
    }
    if(!digits || !match(p,e,"px") || n<8 || n>48)return 0;
    *out=n;return 1;
}
static void parse_css(const char *p,const char *e,WebDoc *doc) {
    while(p<e){
        const char *start=until(p,e,'{'), *last=until(start,e,'}'), *selend=start;
        if(start==e || last==e)return;
        trim(&p,&selend);
        const int body=match(p,selend,"body"), heading=match(p,selend,"h1")||match(p,selend,"h2");
        if(body || heading){
            for(const char *d=start+1;d<last;){
                const char *semi=until(d,last,';'), *colon=until(d,semi,':');
                if(colon<semi){
                    const char *k=colon,*v=colon+1,*ve=semi;
                    trim(&d,&k);trim(&v,&ve);
                    if(match(d,k,"color"))color(v,ve,body?&doc->ink:&doc->heading);
                    if(body && (match(d,k,"background")||match(d,k,"background-color")))color(v,ve,&doc->background);
                    if(body && match(d,k,"padding"))length_px(v,ve,&doc->padding);
                }
                d=semi<last?semi+1:last;
            }
        }
        p=last+1;
    }
}

static void emit(WebDoc *d,size_t *n,char c){
    if(*n+1<WEB_TEXT_MAX)d->body[(*n)++]=c;
}
static void newline(WebDoc *d,size_t *n) {
    while(*n && d->body[*n-1]==' ')--*n;
    if(*n && d->body[*n-1]!='\n')emit(d,n,'\n');
}
int web_local_name(const char *p,size_t n){
    if(n<6 || n>=WEB_NAME_MAX || p[0]=='.' || !match(p+n-5,p+n,".html"))return 0;
    for(size_t i=0;i<n;i++){
        unsigned c=lower((unsigned char)p[i]);
        if(!((c>='0' && c<='9') || (c>='a' && c<='z') || c=='_' || c=='-' || c=='.'))return 0;
    }
    return 1;
}

static unsigned link_index(WebDoc *d,const char *p,const char *end){
    const char *href=0;
    size_t count=0;
    unsigned found=0;
    while(p<end){
        while(p<end && ws(*p))++p;
        if(p==end)break;
        const char *key=p;
        while(p<end && !ws(*p) && *p!='=')++p;
        if(p==key)return 0;
        int is_href=match(key,p,"href");
        while(p<end && ws(*p))++p;
        if(is_href && found++)return 0;
        if(p==end || *p!='='){
            if(is_href)return 0;
            continue;
        }
        ++p;
        while(p<end && ws(*p))++p;
        if(p==end)return 0;
        char quote=(*p=='"' || *p=='\'')?*p++:0;
        const char *v=p;
        if(quote){
            p=until(p,end,quote);
            if(p==end)return 0;
        }else{
            while(p<end && !ws(*p))++p;
        }
        if(is_href){
            count=(size_t)(p-v);
            if(!quote || !web_local_name(v,count))return 0;
            href=v;
        }
        if(quote){
            ++p;
            if(p<end && !ws(*p))return 0;
        }
    }
    if(!href)return 0;
    for(unsigned i=0;i<d->link_count;i++){
        size_t k=0;
        for(;k<count && d->links[i][k]==href[k];++k){}
        if(k==count && !d->links[i][k])return i+1;
    }
    if(d->link_count==WEB_LINK_MAX)return 0;
    char *out=d->links[d->link_count++];
    for(size_t i=0;i<count;i++)out[i]=href[i];
    out[count]=0;
    return d->link_count;
}

static const char *tag_end(const char *p,const char *e) {
    char quote=0;
    for(;p<e;p++){
        char c=*p;
        if(quote){ if(c==quote)quote=0; }
        else if(c=='\'' || c=='"')quote=c;
        else if(c=='>')return p;
    }
    return e;
}
static const char *entity(const char *p,const char *e,char *out){
    if(prefix(p,e,"&amp;")){*out='&';return p+5;}
    if(prefix(p,e,"&lt;")){*out='<';return p+4;}
    if(prefix(p,e,"&gt;")){*out='>';return p+4;}
    if(prefix(p,e,"&quot;")){*out='"';return p+6;}
    if(prefix(p,e,"&nbsp;")){*out=' ';return p+6;}
    *out=*p;return p+1;
}

int web_document(const char *source,size_t length,WebDoc *d){
    if(length>WEB_SOURCE_MAX)return 0;
    d->background=0xf4f4f1;d->ink=0x212624;d->heading=0x17483e;d->padding=24;d->link_count=0;
    size_t n=0;
    const char *p=source,*e=p+length;
    int pre=0;
    while(p<e && n+1<WEB_TEXT_MAX){
        if(*p=='<'){
            if(prefix(p,e,"<!--")){
                p=find(p+4,e,"-->");
                if(p<e)p+=3;
                continue;
            }
            const char *end=tag_end(p+1,e);
            if(end==e)break;
            const char *tag=p+1;int close=tag<end && *tag=='/';
            tag+=close;
            const char *tail=tag;
            while(tail<end && !ws(*tail) && *tail!='/')++tail;
            int style=match(tag,tail,"style"), script=match(tag,tail,"script"),
                hidden=match(tag,tail,"title")||match(tag,tail,"iframe")||match(tag,tail,"object");
            p=end+1;
            if(!close && (style || script || hidden)){
                const char *endtag=style?"</style":script?"</script":match(tag,tail,"title")?"</title":
                    match(tag,tail,"iframe")?"</iframe":"</object";
                const char *stop=find(p,e,endtag);
                if(style)parse_css(p,stop,d);
                p=tag_end(stop,e);
                if(p<e)++p;
                continue;
            }
            int heading=match(tag,tail,"h1")||match(tag,tail,"h2");
            if(heading || match(tag,tail,"p") || match(tag,tail,"div") || match(tag,tail,"li") ||
               match(tag,tail,"br") || match(tag,tail,"section") || match(tag,tail,"pre"))newline(d,&n);
            if(heading && !close){emit(d,&n,'#');emit(d,&n,' ');}
            if(match(tag,tail,"li") && !close){emit(d,&n,'-');emit(d,&n,' ');}
            if(match(tag,tail,"pre"))pre=!close;
            if(!close && match(tag,tail,"a")){
                unsigned index=link_index(d,tail,end);
                if(index){
                    emit(d,&n,'[');emit(d,&n,(char)('0'+index));emit(d,&n,']');emit(d,&n,' ');
                }
            }
            continue;
        }
        char c;
        p=entity(p,e,&c);
        if(ws(c) && !pre){
            if(n && d->body[n-1]!=' ' && d->body[n-1]!='\n')emit(d,&n,' ');
        }else{
            if((unsigned char)c<32 && c!='\n')c=' ';
            if((unsigned char)c>126)c='?';
            emit(d,&n,c);
        }
    }
    while(n && ws(d->body[n-1]))--n;
    d->body[n]=0;
    return n>0;
}
