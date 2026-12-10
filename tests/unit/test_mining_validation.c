#include "test_framework.h"
#include "tollgate_core_mining.h"
#include <mbedtls/sha256.h>
int main(void) {
 uint8_t h[80]={0}, digest[32], tmp[32], target[32];
 mbedtls_sha256(h,80,tmp,0); mbedtls_sha256(tmp,32,digest,0);
 for(int i=0;i<32;i++) target[i]=digest[31-i];
 ASSERT_EQ_INT(ESP_OK,tollgate_core_mining_validate_share(h,0,target,32),"at target accepted");
 target[31]--;
 ASSERT(tollgate_core_mining_validate_share(h,0,target,32)!=ESP_OK,"target below hash rejected");
 ASSERT_EQ_INT(ESP_ERR_INVALID_ARG,tollgate_core_mining_validate_share(NULL,0,target,32),"null header");
 ASSERT_EQ_INT(ESP_ERR_INVALID_ARG,tollgate_core_mining_validate_share(h,0,NULL,32),"null target");
 ASSERT_EQ_INT(ESP_ERR_INVALID_ARG,tollgate_core_mining_validate_share(h,0,target,31),"short target");
 ASSERT_EQ_INT(ESP_ERR_INVALID_ARG,tollgate_core_mining_validate_share(h,0,target,33),"long target");
 memset(target,0,32);
 ASSERT_EQ_INT(ESP_ERR_INVALID_ARG,tollgate_core_mining_validate_share(h,0,target,32),"zero target");
 TEST_SUMMARY();
}
