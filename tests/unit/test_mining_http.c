/* Real HTTP share handler with isolated transport/accounting dependencies.
 * Build: gcc -std=gnu17 -Wall -Wextra -Wno-unused-parameter -I stubs
 * -I /usr/include/cjson -I ../../components/tollgate_core/src
 * test_mining_http.c -lcjson -lm -o test_mining_http
 * The validator is deliberately stubbed: core PoW tests cover its algorithm.
 */
#include <assert.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <limits.h>
#include "cJSON.h"
#include "esp_err.h"
#include "tollgate_core_mining.h"
#include "../../main/stratum_proxy.h"

typedef struct {
    size_t content_len;
    const char *body;
    size_t offset;
    int status;
    char response[256];
} httpd_req_t;
typedef struct { bool active; int payment_method; } tg_session_t;
typedef struct { int price_per_step; int step_size_ms; } tollgate_config_t;
#define TG_PAYMENT_MINING 1
static stratum_job_t job;
static bool no_job, no_stats, existing;
static int validations, submissions, credits, updates;
static esp_err_t validation_result, upstream_result;
static uint8_t seen_header[80], seen_target[32];
static uint32_t seen_nonce;
static int seen_target_len;
static tollgate_mining_client_stats_t stats;
static tg_session_t session;
static tollgate_config_t config = {1, 1000};
static esp_err_t get_client_ip(httpd_req_t *r, uint32_t *ip) { *ip = 42; return ESP_OK; }
static int httpd_req_recv(httpd_req_t *r, char *out, size_t n) {
    if (!r->body) return -1;
    if (n > 7) n = 7; /* exercise fragmented reads */
    memcpy(out, r->body + r->offset, n); r->offset += n; return (int)n;
}
static void httpd_resp_set_status(httpd_req_t *r, const char *s) { r->status = atoi(s); }
static void httpd_resp_set_type(httpd_req_t *r, const char *s) { }
static void httpd_resp_send(httpd_req_t *r, const char *s, size_t n) {
    assert(n < sizeof(r->response)); memcpy(r->response, s, n); r->response[n] = 0;
}
const stratum_job_t *stratum_proxy_get_current_job(void) { return no_job ? NULL : &job; }
esp_err_t tollgate_core_mining_validate_share(const uint8_t *h, uint32_t n, const uint8_t *t, int len) {
    validations++; memcpy(seen_header, h, 80); seen_nonce = n;
    seen_target_len = len; if (len == 32) memcpy(seen_target, t, 32);
    return validation_result;
}
static esp_err_t stratum_client_submit_share(uint32_t id, uint32_t n, uint32_t time) {
    assert(validations == 1); assert(validation_result == ESP_OK);
    assert(id == job.job_id && n == seen_nonce && time == 0x11223344);
    submissions++; return upstream_result;
}
void tollgate_core_mining_update_hashrate(uint32_t ip, bool accepted) { updates++; stats.hashrate_ghs = accepted ? 2 : 0; }
tollgate_mining_client_stats_t *tollgate_core_mining_get_or_create_client(uint32_t ip) { return no_stats ? NULL : &stats; }
double tollgate_core_mining_get_current_hashprice(void) { return 1; }
uint64_t tollgate_core_mining_shares_to_allotment_ms(double h, double p, int price, int step) { return 1000; }
static const tollgate_config_t *tollgate_config_get(void) { return &config; }
static tg_session_t *tollgate_core_session_find_by_ip(uint32_t ip) { return existing ? &session : NULL; }
static tg_session_t *tollgate_core_session_create(uint32_t ip, uint64_t ms) { credits++; return &session; }
static void tollgate_core_session_extend(tg_session_t *s, uint64_t ms) { credits++; }
#define TOLLGATE_MINING_HTTP_TEST
#include "../../main/tollgate_api.c"

static void reset(void) {
    memset(&job, 0, sizeof(job)); job.valid = true; job.job_id = 7;
    job.version = 0x01020304; job.nbits = 0x1d00ffff;
    memset(job.prevhash, 0x55, 32); memset(job.merkle_root, 0xaa, 32);
    job.target[4] = 0xff; job.target_len = 32;
    no_job = no_stats = existing = false;
    validations = submissions = credits = updates = 0;
    validation_result = ESP_FAIL; upstream_result = ESP_OK;
}
static httpd_req_t request(const char *body) {
    httpd_req_t r = {.body = body, .content_len = strlen(body), .status = 200};
    assert(api_post_mining_share(&r) == ESP_OK); return r;
}
static void accepted(httpd_req_t *r, bool value) {
    assert(r->status == 200);
    cJSON *j = cJSON_Parse(r->response); assert(j);
    cJSON *a = cJSON_GetObjectItem(j, "accepted"); assert(cJSON_IsBool(a));
    assert((bool)cJSON_IsTrue(a) == value); cJSON_Delete(j);
}
static const char *valid = "{\"job_id\":7,\"nonce\":2712847316,\"ntime\":287454020,\"version\":16909060}";
int main(void) {
    reset(); httpd_req_t r = request(valid);
    accepted(&r, false); assert(validations == 1 && submissions == 0 && credits == 0);
    assert(seen_nonce == 0xa1b2c3d4 && seen_target_len == 32);
    assert(memcmp(seen_target, job.target, 32) == 0);
    const uint8_t prefix[] = {1,2,3,4}; assert(memcmp(seen_header, prefix, 4) == 0);
    assert(memcmp(seen_header+4, job.prevhash, 32) == 0);
    assert(memcmp(seen_header+36, job.merkle_root, 32) == 0);
    const uint8_t suffix[] = {0x11,0x22,0x33,0x44,0x1d,0,0xff,0xff,0xa1,0xb2,0xc3,0xd4};
    assert(memcmp(seen_header+68, suffix, 12) == 0);
    reset(); validation_result = ESP_OK; r = request(valid); accepted(&r, true); assert(submissions == 1 && credits == 1);
    reset(); validation_result = ESP_OK; existing = true; session.active = true; session.payment_method = TG_PAYMENT_MINING;
    r = request(valid); accepted(&r, true); assert(credits == 1);
    reset(); validation_result = ESP_OK; upstream_result = ESP_FAIL;
    r = request(valid); accepted(&r, false); assert(submissions == 1 && credits == 0);
    reset(); job.job_id++; r = request(valid); accepted(&r, false); assert(!validations && !submissions && !credits);
    reset(); no_job = true; r = request(valid); accepted(&r, false); assert(!validations && !submissions && !credits);
    reset(); job.valid = false; r = request(valid); accepted(&r, false); assert(!validations && !submissions && !credits);
    reset(); job.version++; r = request(valid); accepted(&r, false); assert(!validations && !submissions && !credits);
    reset(); r = request("{\"job_id\":7,\"nonce\":4294967295,\"ntime\":4294967295,\"version\":16909060}");
    accepted(&r, false); assert(validations == 1 && seen_nonce == UINT32_MAX);
    reset(); r = request("{\"job_id\":7,\"nonce\":0,\"ntime\":0,\"version\":16909060}");
    accepted(&r, false); assert(validations == 1 && seen_nonce == 0);
    const char *bad[] = {"{}", "null", "garbage", "{\"job_id\":7,\"nonce\":0,\"ntime\":0}", "{\"job_id\":7,\"nonce\":0,\"ntime\":0,\"version\":0} trailing"};
    for (size_t i=0; i<sizeof(bad)/sizeof(*bad); i++) { reset(); r=request(bad[i]); assert(r.status==400 && !submissions && !credits); }
    const char *fields[] = {"job_id", "nonce", "ntime", "version"};
    const char *values[] = {"-1", "4294967296", "0.5", "1e999", "null", "true", "\"7\"", "[]", "{}"};
    for (size_t i=0; i<4; i++) for (size_t k=0; k<sizeof(values)/sizeof(*values); k++) {
        char body[256]; snprintf(body,sizeof(body),"{\"job_id\":%s,\"nonce\":%s,\"ntime\":%s,\"version\":%s}",
            i==0?values[k]:"7", i==1?values[k]:"0", i==2?values[k]:"0", i==3?values[k]:"16909060");
        reset(); r=request(body); if(r.status!=400) fprintf(stderr,"not rejected: %s (%s)\n", fields[i],values[k]);
        assert(r.status==400 && !validations && !submissions && !credits);
    }
    reset(); char boundary[513]; memset(boundary,' ',512); memcpy(boundary,valid,strlen(valid)); boundary[512]=0;
    r=request(boundary); accepted(&r,false); assert(validations==1);
    const size_t lengths[] = {0, 513, SIZE_MAX, (size_t)UINT32_MAX + 1};
    for(size_t i=0;i<sizeof(lengths)/sizeof(*lengths);i++) {
        reset(); r=(httpd_req_t){.content_len=lengths[i],.status=200}; api_post_mining_share(&r);
        assert(r.status==400 && !validations && !submissions);
    }
    reset(); r=(httpd_req_t){.content_len=10,.status=200}; api_post_mining_share(&r); assert(r.status==400);
    reset(); validation_result=ESP_OK; no_stats=true; r=request(valid); accepted(&r,true); assert(!credits);
    puts("mining HTTP handler tests passed"); return 0;
}
