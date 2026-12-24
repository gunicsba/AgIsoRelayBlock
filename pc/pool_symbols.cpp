// What EMBED_FILES gives the firmware: the first byte of the object pool and the one after its last.
#include <cstdint>

extern const unsigned char RELAYBLOCK_POOL[];
extern const unsigned int RELAYBLOCK_POOL_SIZE;

extern const uint8_t* const object_pool_iop_start = RELAYBLOCK_POOL;
extern const uint8_t* const object_pool_iop_end = RELAYBLOCK_POOL + RELAYBLOCK_POOL_SIZE;
