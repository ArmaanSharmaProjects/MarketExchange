#pragma once
#include <cstdint>
#include <array>
#include <limits>

namespace orderbook {
    class PriceLevelBitSet{
        private:
            std::array<uint64_t, 64> blocks_{0};

        public:
            inline void setBit(uint32_t price_idx) {
                uint32_t word_idx = price_idx >> 6;  // Divides by 64
                uint32_t bit_idx  = price_idx & 63;  // Modulo 64
                blocks_[word_idx] |= (1ULL << bit_idx);
            }

            inline void clearBit(uint32_t price_idx) {
                uint32_t word_idx = price_idx >> 6;  // Divides by 64
                uint32_t bit_idx  = price_idx & 63;  // Modulo 64
                blocks_[word_idx] &= ~(1ULL << bit_idx);
            }

            inline uint32_t findFirstSetBit() const {
                for (uint32_t index = 0; index < 64; index++){
                    uint64_t block = blocks_[index];
                    if (block != 0){
                        return (index*64 + __builtin_ctzll(block));
                    }
                }
                return std::numeric_limits<uint32_t>::max(); // max sentinel
            }

            inline uint32_t findLastSetBit() const{
                for (int32_t index = 63; index >=0; index--){
                    uint64_t block = blocks_[index];
                    if (block != 0){
                        return (index * 64) + (63 - __builtin_clzll(block));
                    }
                }
                return std::numeric_limits<uint32_t>::max(); // max sentinel
            }
    };
}