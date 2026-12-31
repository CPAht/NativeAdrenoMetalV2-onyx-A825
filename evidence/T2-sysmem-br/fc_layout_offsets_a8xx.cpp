#include <cstdio>
#include <cstddef>
#include <cstdint>
enum fd_lrz_gpu_dir { LE, GE, INVALID };
struct L8 {
   static constexpr size_t FC_SIZE = 2048;
   union { struct { uint8_t fc1_a[FC_SIZE]; uint8_t fc1_b[FC_SIZE]; }; uint8_t fc1[FC_SIZE * 2]; };
   union { struct { uint8_t fc2_a[FC_SIZE]; uint8_t fc2_b[FC_SIZE]; }; uint8_t fc2[FC_SIZE * 2]; };
   union {
      struct {
         struct {
            enum fd_lrz_gpu_dir dir_track;
            uint8_t _padding0[47];
            uint32_t gras_lrz_depth_view;
            uint8_t gras_lrz_depth_view_2;
            uint8_t _padding1[3];
            float depth_clear_val;
            uint8_t _padding2[4];
            uint8_t _padding3[1024-64];
         } buffer[2];
         uint32_t bv_cur_buffer; uint8_t _p0[60];
         uint8_t _p1[1024-64];
         uint32_t br_cur_buffer; uint8_t _p2[60];
         uint8_t _p3[1024-64];
      };
      uint8_t metadata[4096];
   };
   struct { uint8_t data[2048]; } wrdisbuf[2];
   struct { uint8_t data[8096]; } compmaskidx[2];
} __attribute__((packed));
int main(){
  using L = L8;
  printf("sizeof=%zu (0x%zx)\n", sizeof(L), sizeof(L));
  printf("fc1=%zu fc2=%zu metadata=%zu\n", offsetof(L, fc1), offsetof(L, fc2), offsetof(L, metadata));
  printf("buf0.clear=%zu buf1=%zu buf1.clear=%zu\n", offsetof(L, buffer[0].depth_clear_val),
         offsetof(L, buffer[1]), offsetof(L, buffer[1].depth_clear_val));
  printf("bv=%zu br=%zu\n", offsetof(L, bv_cur_buffer), offsetof(L, br_cur_buffer));
  printf("wrdisbuf=%zu compmaskidx=%zu\n", offsetof(L, wrdisbuf), offsetof(L, compmaskidx));
  printf("buffer0 view=%zu view2=%zu\n", offsetof(L, buffer[0].gras_lrz_depth_view), offsetof(L, buffer[0].gras_lrz_depth_view_2));
}
