#include <cstdio>
#include <cstddef>
#include <cstdint>
enum fd_lrz_gpu_dir { LE, GE, INVALID };
// A7XX replica: Mesa has static_assert(sizeof==0x1800) and fc2@0x1000, so if this replica
// reproduces those two numbers, the same method is trustworthy for A8XX.
struct L7 {
   static constexpr size_t FC_SIZE = 1024;
   union { struct { uint8_t a[FC_SIZE]; uint8_t b[FC_SIZE]; }; uint8_t fc1[FC_SIZE*2]; };
   union {
      struct {
         struct {
            enum fd_lrz_gpu_dir dir_track;
            uint8_t _p0[47];
            uint32_t gras_lrz_depth_view;
            uint8_t gras_lrz_depth_view_2;
            uint8_t _p1[3];
            float depth_clear_val;
            uint8_t _p2[4];
         } buffer[2];
         uint32_t bv_cur_buffer; uint8_t _p3[60];
         uint32_t br_cur_buffer; uint8_t _p4[60];
      };
      uint8_t metadata[512];
   };
   uint8_t _padding4[1536];
   union { struct { uint8_t c[FC_SIZE]; uint8_t d[FC_SIZE]; }; uint8_t fc2[FC_SIZE*2]; };
} __attribute__((packed));
static_assert(sizeof(L7) == 0x1800, "replica must reproduce Mesa's A7XX size assert");
static_assert(offsetof(L7, fc2) == 0x1000, "replica must reproduce Mesa's A7XX fc2 assert");
int main(){ printf("L7 sizeof=0x%zx fc2=0x%zx buffer1.clear=%zu br=%zu\n", sizeof(L7), offsetof(L7, fc2),
   offsetof(L7, buffer[1].depth_clear_val), offsetof(L7, br_cur_buffer)); }
