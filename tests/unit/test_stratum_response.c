/* Illustrative JSON-RPC fixtures, not captured pool traffic.
 * Compile the production adapter, not a copied implementation. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "freertos/semphr.h"
#include "../../main/stratum_client.c"

struct test_sem { int count; int binary; };
static const char *response;
static int offset, writes, reads, write_limit, write_failure;
static char sent[1024];
static int sent_len;
static tollgate_config_t config;
const tollgate_config_t *tollgate_config_get(void) { return &config; }
const tollgate_identity_t *identity_get(void) { static tollgate_identity_t i; return &i; }
void stratum_proxy_set_job(const stratum_job_t *j) { (void)j; }
void tollgate_core_mining_set_current_nbits(uint32_t n) { (void)n; }
void tls_worker_submit(const char *s) { (void)s; }
void vTaskDelay(unsigned t) { (void)t; }
void vTaskDelete(TaskHandle_t t) { (void)t; }
int xTaskCreate(void (*f)(void*), const char*n, unsigned a, void*b, unsigned c, TaskHandle_t*d) { return 1; }
SemaphoreHandle_t xSemaphoreCreateMutex(void) { struct test_sem *s=calloc(1,sizeof(*s)); s->count=1; return s; }
SemaphoreHandle_t xSemaphoreCreateBinary(void) { struct test_sem *s=calloc(1,sizeof(*s)); s->binary=1; return s; }
int xSemaphoreGive(SemaphoreHandle_t s) { assert(!s->count); s->count=1; return 1; }
int xSemaphoreTake(SemaphoreHandle_t s, unsigned timeout) {
    if (!s->count && timeout && s->binary && response) {
        assert(s_lock->count == 1); /* reader must be able to acquire state lock */
        assert(s_submit_lock->count == 0); /* other submits remain serialized */
        s_running=true;
        stratum_client_task(NULL); /* existing sole socket reader */
    }
    if (!s->count) return 0;
    s->count=0; return 1;
}
esp_transport_handle_t esp_transport_tcp_init(void) { return (void*)1; }
int esp_transport_connect(esp_transport_handle_t t,const char*h,int p,int ms) { return 0; }
int esp_transport_close(esp_transport_handle_t t) { return 0; }
int esp_transport_destroy(esp_transport_handle_t t) { return 0; }
int esp_transport_read(esp_transport_handle_t t,char*b,int n,int ms) {
    reads++;
    if (!response || !response[offset]) { s_running=false; return -1; }
    *b=response[offset++];
    if (!response[offset]) s_running=false;
    return 1;
}
int esp_transport_write(esp_transport_handle_t t,const char*b,int n,int ms) {
    writes++;
    if (write_failure && writes>=write_failure) return -1;
    if (write_limit && n>write_limit) n=write_limit;
    memcpy(sent+sent_len,b,n); sent_len+=n; sent[sent_len]=0;
    return n;
}
static void run(const char *name,const char *fixture,int accepted,int rejected,int limit,int failure) {
    assert(stratum_client_init()==ESP_OK);
    s_state.connected=true; s_transport=(void*)1;
    response=fixture; offset=writes=reads=sent_len=0; write_limit=limit; write_failure=failure;
    esp_err_t result=stratum_client_submit_share(1,2,3);
    assert((result==ESP_OK)==accepted);
    assert(result == (accepted ? ESP_OK : rejected ? STRATUM_SUBMIT_REJECTED : STRATUM_SUBMIT_TRANSPORT_ERROR));
    assert(s_state.shares_accepted==(unsigned)accepted);
    assert(s_state.shares_rejected==(unsigned)rejected);
    if (!fixture) assert(reads==0); /* submit must never read socket */
    if (limit && !failure) assert(writes>1 && sent[sent_len-1]=='\n');
    printf("PASS %s (status=%d)\n",name,result);
}
int main(void) {
    run("timeout must not credit",NULL,0,0,0,0);
    run("accepted","{\"id\":1,\"result\":true,\"error\":null}\n",1,0,0,0);
    run("rejected","{\"id\":1,\"result\":false,\"error\":null}\n",0,1,0,0);
    run("pool error","{\"id\":1,\"result\":null,\"error\":[23,\"low difficulty\",null]}\n",0,1,0,0);
    run("conflicting error","{\"id\":1,\"result\":true,\"error\":[23,\"bad\",null]}\n",0,1,0,0);
    run("mismatched","{\"id\":2,\"result\":true,\"error\":null}\n",0,0,0,0);
    run("string id","{\"id\":\"1\",\"result\":true,\"error\":null}\n",0,0,0,0);
    run("fraction id","{\"id\":1.5,\"result\":true,\"error\":null}\n",0,0,0,0);
    run("non boolean","{\"id\":1,\"result\":1,\"error\":null}\n",0,0,0,0);
    run("missing error","{\"id\":1,\"result\":true}\n",0,0,0,0);
    run("malformed","not json\n",0,0,0,0);
    run("partial writes","{\"id\":1,\"result\":true,\"error\":null}\n",1,0,7,0);
    run("failed partial write",NULL,0,0,7,2);
    run("write failure",NULL,0,0,0,1);
    run("trailing junk","{\"id\":1,\"result\":true,\"error\":null}junk\n",0,0,0,0);
    run("truncated line","{\"id\":1,\"result\":true,\"error\":null}",0,0,0,0);
    run("interleaved notification and wrong id","{\"method\":\"mining.set_difficulty\",\"params\":[32]}\n{\"id\":2,\"result\":true,\"error\":null}\n{\"id\":1,\"result\":true,\"error\":null}\n",1,0,0,0);
    run("late response cannot credit next submit",NULL,0,0,0,0);
    s_state.connected=true; s_transport=(void*)1;
    response="{\"id\":1,\"result\":true,\"error\":null}\n{\"id\":2,\"result\":false,\"error\":null}\n";
    offset=sent_len=writes=0;
    assert(stratum_client_submit_share(1,2,3)==STRATUM_SUBMIT_REJECTED);
    assert(s_state.shares_accepted==0 && s_state.shares_rejected==1);
    puts("PASS late response ignored, subsequent matching rejection returned");
    return 0;
}
