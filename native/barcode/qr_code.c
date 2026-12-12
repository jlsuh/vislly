#include "barcode.h"

#include <stdbool.h>
#include <stdint.h>

#include "unicode_to_sjis.h"

#define MAX_QR_CODEWORDS 4096
#define MAX_QR_INPUT_LEN 32768
#define MAX_QR_MODULES 177
#define MAX_SEGMENTS 4096
#define UNREACHABLE_BITS 0x3FFFFFFF
#define NEW_SEGMENT_FLAG 0x80
#define QR_VERSION_COUNT 41
#define MAX_QR_VERSION 40
#define VERSION_CAPACITY_LEN 160

#define MODULE_BASE_SIZE 4
#define QUIET_ZONE_MULTIPLIER 4

#define BITS_PER_BYTE 8

#define NUMERIC_MODE_INDICATOR 1
#define ALPHANUMERIC_MODE_INDICATOR 2
#define BYTE_MODE_INDICATOR 4
#define KANJI_MODE_INDICATOR 8

#define MODE_INDICATOR_BITS 4
#define MAX_TERMINATOR_LENGTH 4

#define CCI_BITS_NUMERIC_V1_9 10
#define CCI_BITS_NUMERIC_V10_26 12
#define CCI_BITS_NUMERIC_V27_40 14

#define CCI_BITS_ALPHANUMERIC_V1_9 9
#define CCI_BITS_ALPHANUMERIC_V10_26 11
#define CCI_BITS_ALPHANUMERIC_V27_40 13

#define CCI_BITS_BYTE_V1_9 8
#define CCI_BITS_BYTE_V10_26 16
#define CCI_BITS_BYTE_V27_40 16

#define CCI_BITS_KANJI_V1_9 8
#define CCI_BITS_KANJI_V10_26 10
#define CCI_BITS_KANJI_V27_40 12

#define NUMERIC_GROUP_SIZE 3
#define NUMERIC_GROUP_BITS_1 4
#define NUMERIC_GROUP_BITS_2 7
#define NUMERIC_GROUP_BITS_3 10

#define ALPHA_PAIR_MULTIPLIER 45
#define ALPHA_PAIR_BITS 11
#define ALPHA_SINGLE_BITS 6

#define KANJI_BITS_PER_CHAR 13

#define SJIS_TRAILER_MIN 0x40
#define SJIS_TRAILER_MAX 0xFC
#define SJIS_TRAILER_INVALID 0x7F

#define SJIS_KANJI_BLOCK_1_MIN 0x8140
#define SJIS_KANJI_BLOCK_1_MAX 0x9FFC
#define SJIS_KANJI_BLOCK_2_MIN 0xE040
#define SJIS_KANJI_BLOCK_2_MAX 0xEBBF

#define SJIS_KANJI_BLOCK_2_OFFSET 0xC140
#define SJIS_KANJI_MULTIPLIER 0xC0
#define LSB_MASK 0xFF

#define UTF8_1_BYTE_MAX 0x7F

#define UTF8_2_BYTE_MASK 0xE0
#define UTF8_2_BYTE_PREFIX 0xC0
#define UTF8_2_BYTE_DATA_MASK 0x1F

#define UTF8_3_BYTE_MASK 0xF0
#define UTF8_3_BYTE_PREFIX 0xE0
#define UTF8_3_BYTE_DATA_MASK 0x0F

#define UTF8_4_BYTE_MASK 0xF8
#define UTF8_4_BYTE_PREFIX 0xF0
#define UTF8_4_BYTE_DATA_MASK 0x07

#define UTF8_CONTINUATION_MASK 0x3F

#define VERSION_GROUP_2_START 10
#define VERSION_GROUP_3_START 27

#define MAX_BLOCKS 81
#define MAX_EC_CODEWORDS_PER_BLOCK 68

#define DIRECTION_UP 1

#define FINDER_PATTERN_AREA_SIZE 8
#define FINDER_PATTERN_INNER_OFFSET 2
#define FINDER_PATTERN_INNER_SIZE 3
#define FINDER_PATTERN_SIZE 7

#define ALIGNMENT_PATTERN_CENTER_OFFSET 2
#define ALIGNMENT_PATTERN_SIZE 5
#define MAX_ALIGNMENT_COORDS 7
#define NO_ALIGNMENT_VERSION 1

#define TIMING_PATTERN_COORD 6
#define TIMING_PATTERN_END_MARGIN 9

#define FORMAT_INFO_BCH_BITS 10
#define FORMAT_INFO_BITS 15
#define FORMAT_INFO_COORD 8
#define FORMAT_INFO_DATA_BITS 5
#define FORMAT_INFO_MASK_PATTERN 0x5412
#define FORMAT_INFO_POLY 0x537

#define VERSION_MODULES_BASE 17
#define VERSION_MODULES_STEP 4

#define VERSION_INFO_BCH_BITS 12
#define VERSION_INFO_BITS 18
#define VERSION_INFO_DATA_BITS 6
#define VERSION_INFO_EDGE_OFFSET 11
#define VERSION_INFO_MAX_COORD 5
#define VERSION_INFO_MIN_VERSION 7
#define VERSION_INFO_POLY 0x1F25

#define PENALTY_N1 3
#define PENALTY_N2 3
#define PENALTY_N3 40
#define PENALTY_N4 10

#define ECI_MODE_INDICATOR 7
#define ECI_UTF8_DESIGNATOR 26
#define ECI_DESIGNATOR_BITS 8

typedef enum { EC_L, EC_M, EC_Q, EC_H } ErrorCorrectionLevel;

typedef struct {
    int version;
    ErrorCorrectionLevel ec_level;
    int data_codewords;
    int num_blocks_g1;
    int c_g1;
    int k_g1;
    int num_blocks_g2;
    int c_g2;
    int k_g2;
} VersionCapacity;

typedef struct {
    Canvas *canvas;
    const VersionCapacity *vc;
    int version;
    int grid_dim;
    int quiet_zone_width;
    int mask_pattern;
    ErrorCorrectionLevel ec_level;
} QRContext;

typedef struct {
    int grid_dim;
    int version;
    int row;
    int col;
    int dir;
    int step_row;
    int step_col;
} QRZigZag;

typedef struct {
    const uint8_t *data;
    uint8_t *ec;
    int data_len;
    int ec_len;
} RSBlock;

typedef struct {
    int mode;
    int start;
    int len;
} QRSegment;

typedef bool (*MaskEvaluator)(int, int);

typedef enum {
    STATE_NUMERIC_0,
    STATE_NUMERIC_1,
    STATE_NUMERIC_2,
    STATE_ALPHANUMERIC_0,
    STATE_ALPHANUMERIC_1,
    STATE_BYTE,
    STATE_KANJI,
    STATE_COUNT
} SegmentationState;

static uint8_t codeword_buffer[MAX_QR_CODEWORDS];
static int global_bit_offset = 0;
static uint8_t interleaved_codewords[MAX_QR_CODEWORDS];

static const char *qr_data;
static ErrorCorrectionLevel error_correction_level = EC_M;

static bool kanji_mode_enabled = true;
static bool requires_utf8_eci = false;
static uint8_t processed_data[MAX_QR_INPUT_LEN];
static int processed_data_len = 0;

static uint8_t eval_base_grid[MAX_QR_MODULES][MAX_QR_MODULES];
static uint8_t eval_grid[MAX_QR_MODULES][MAX_QR_MODULES];

static int module_size = 0;

static QRSegment segments[MAX_SEGMENTS];
static int num_segments = 0;

static uint8_t segmentation_trace[MAX_QR_INPUT_LEN][STATE_COUNT];
static int unit_offsets[MAX_QR_INPUT_LEN + 1];

static char length_probe_buffer[MAX_QR_INPUT_LEN];
static int code_point_offsets[BARCODE_BUFFER_SIZE + 1];

static const int STATE_MODES[STATE_COUNT] = {
    NUMERIC_MODE_INDICATOR,      NUMERIC_MODE_INDICATOR, NUMERIC_MODE_INDICATOR, ALPHANUMERIC_MODE_INDICATOR,
    ALPHANUMERIC_MODE_INDICATOR, BYTE_MODE_INDICATOR,    KANJI_MODE_INDICATOR,
};

static const int EC_FORMAT_BITS[] = {1, 0, 3, 2};
static const int FORMAT_INFO_COL[FORMAT_INFO_BITS] = {0, 1, 2, 3, 4, 5, 7, 8, 8, 8, 8, 8, 8, 8, 8};
static const int FORMAT_INFO_ROW[FORMAT_INFO_BITS] = {8, 8, 8, 8, 8, 8, 8, 8, 7, 5, 4, 3, 2, 1, 0};
static const int PAD_PATTERN[] = {0xEC, 0x11};
static const uint8_t PENALTY_RULE_3_PATTERN[7] = {1, 0, 1, 1, 1, 0, 1};

static const char SPECIAL_ALPHANUMERIC_CHARS[] = " $%*+-./:";

static const VersionCapacity VERSION_CAPACITIES[VERSION_CAPACITY_LEN] = {
    {1,  EC_L, 19,   1,  26,  19,  0,  0,   0  },
    {1,  EC_M, 16,   1,  26,  16,  0,  0,   0  },
    {1,  EC_Q, 13,   1,  26,  13,  0,  0,   0  },
    {1,  EC_H, 9,    1,  26,  9,   0,  0,   0  },
    {2,  EC_L, 34,   1,  44,  34,  0,  0,   0  },
    {2,  EC_M, 28,   1,  44,  28,  0,  0,   0  },
    {2,  EC_Q, 22,   1,  44,  22,  0,  0,   0  },
    {2,  EC_H, 16,   1,  44,  16,  0,  0,   0  },
    {3,  EC_L, 55,   1,  70,  55,  0,  0,   0  },
    {3,  EC_M, 44,   1,  70,  44,  0,  0,   0  },
    {3,  EC_Q, 34,   2,  35,  17,  0,  0,   0  },
    {3,  EC_H, 26,   2,  35,  13,  0,  0,   0  },
    {4,  EC_L, 80,   1,  100, 80,  0,  0,   0  },
    {4,  EC_M, 64,   2,  50,  32,  0,  0,   0  },
    {4,  EC_Q, 48,   2,  50,  24,  0,  0,   0  },
    {4,  EC_H, 36,   4,  25,  9,   0,  0,   0  },
    {5,  EC_L, 108,  1,  134, 108, 0,  0,   0  },
    {5,  EC_M, 86,   2,  67,  43,  0,  0,   0  },
    {5,  EC_Q, 62,   2,  33,  15,  2,  34,  16 },
    {5,  EC_H, 46,   2,  33,  11,  2,  34,  12 },
    {6,  EC_L, 136,  2,  86,  68,  0,  0,   0  },
    {6,  EC_M, 108,  4,  43,  27,  0,  0,   0  },
    {6,  EC_Q, 76,   4,  43,  19,  0,  0,   0  },
    {6,  EC_H, 60,   4,  43,  15,  0,  0,   0  },
    {7,  EC_L, 156,  2,  98,  78,  0,  0,   0  },
    {7,  EC_M, 124,  4,  49,  31,  0,  0,   0  },
    {7,  EC_Q, 88,   2,  32,  14,  4,  33,  15 },
    {7,  EC_H, 66,   4,  39,  13,  1,  40,  14 },
    {8,  EC_L, 194,  2,  121, 97,  0,  0,   0  },
    {8,  EC_M, 154,  2,  60,  38,  2,  61,  39 },
    {8,  EC_Q, 110,  4,  40,  18,  2,  41,  19 },
    {8,  EC_H, 86,   4,  40,  14,  2,  41,  15 },
    {9,  EC_L, 232,  2,  146, 116, 0,  0,   0  },
    {9,  EC_M, 182,  3,  58,  36,  2,  59,  37 },
    {9,  EC_Q, 132,  4,  36,  16,  4,  37,  17 },
    {9,  EC_H, 100,  4,  36,  12,  4,  37,  13 },
    {10, EC_L, 274,  2,  86,  68,  2,  87,  69 },
    {10, EC_M, 216,  4,  69,  43,  1,  70,  44 },
    {10, EC_Q, 154,  6,  43,  19,  2,  44,  20 },
    {10, EC_H, 122,  6,  43,  15,  2,  44,  16 },
    {11, EC_L, 324,  4,  101, 81,  0,  0,   0  },
    {11, EC_M, 254,  1,  80,  50,  4,  81,  51 },
    {11, EC_Q, 180,  4,  50,  22,  4,  51,  23 },
    {11, EC_H, 140,  3,  36,  12,  8,  37,  13 },
    {12, EC_L, 370,  2,  116, 92,  2,  117, 93 },
    {12, EC_M, 290,  6,  58,  36,  2,  59,  37 },
    {12, EC_Q, 206,  4,  46,  20,  6,  47,  21 },
    {12, EC_H, 158,  7,  42,  14,  4,  43,  15 },
    {13, EC_L, 428,  4,  133, 107, 0,  0,   0  },
    {13, EC_M, 334,  8,  59,  37,  1,  60,  38 },
    {13, EC_Q, 244,  8,  44,  20,  4,  45,  21 },
    {13, EC_H, 180,  12, 33,  11,  4,  34,  12 },
    {14, EC_L, 461,  3,  145, 115, 1,  146, 116},
    {14, EC_M, 365,  4,  64,  40,  5,  65,  41 },
    {14, EC_Q, 261,  11, 36,  16,  5,  37,  17 },
    {14, EC_H, 197,  11, 36,  12,  5,  37,  13 },
    {15, EC_L, 523,  5,  109, 87,  1,  110, 88 },
    {15, EC_M, 415,  5,  65,  41,  5,  66,  42 },
    {15, EC_Q, 295,  5,  54,  24,  7,  55,  25 },
    {15, EC_H, 223,  11, 36,  12,  7,  37,  13 },
    {16, EC_L, 589,  5,  122, 98,  1,  123, 99 },
    {16, EC_M, 453,  7,  73,  45,  3,  74,  46 },
    {16, EC_Q, 325,  15, 43,  19,  2,  44,  20 },
    {16, EC_H, 253,  3,  45,  15,  13, 46,  16 },
    {17, EC_L, 647,  1,  135, 107, 5,  136, 108},
    {17, EC_M, 507,  10, 74,  46,  1,  75,  47 },
    {17, EC_Q, 367,  1,  50,  22,  15, 51,  23 },
    {17, EC_H, 283,  2,  42,  14,  17, 43,  15 },
    {18, EC_L, 721,  5,  150, 120, 1,  151, 121},
    {18, EC_M, 563,  9,  69,  43,  4,  70,  44 },
    {18, EC_Q, 397,  17, 50,  22,  1,  51,  23 },
    {18, EC_H, 313,  2,  42,  14,  19, 43,  15 },
    {19, EC_L, 795,  3,  141, 113, 4,  142, 114},
    {19, EC_M, 627,  3,  70,  44,  11, 71,  45 },
    {19, EC_Q, 445,  17, 47,  21,  4,  48,  22 },
    {19, EC_H, 341,  9,  39,  13,  16, 40,  14 },
    {20, EC_L, 861,  3,  135, 107, 5,  136, 108},
    {20, EC_M, 669,  3,  67,  41,  13, 68,  42 },
    {20, EC_Q, 485,  15, 54,  24,  5,  55,  25 },
    {20, EC_H, 385,  15, 43,  15,  10, 44,  16 },
    {21, EC_L, 932,  4,  144, 116, 4,  145, 117},
    {21, EC_M, 714,  17, 68,  42,  0,  0,   0  },
    {21, EC_Q, 512,  17, 50,  22,  6,  51,  23 },
    {21, EC_H, 406,  19, 46,  16,  6,  47,  17 },
    {22, EC_L, 1006, 2,  139, 111, 7,  140, 112},
    {22, EC_M, 782,  17, 74,  46,  0,  0,   0  },
    {22, EC_Q, 568,  7,  54,  24,  16, 55,  25 },
    {22, EC_H, 442,  34, 37,  13,  0,  0,   0  },
    {23, EC_L, 1094, 4,  151, 121, 5,  152, 122},
    {23, EC_M, 860,  4,  75,  47,  14, 76,  48 },
    {23, EC_Q, 614,  11, 54,  24,  16, 55,  25 },
    {23, EC_H, 464,  16, 45,  15,  14, 46,  16 },
    {24, EC_L, 1174, 6,  147, 117, 4,  148, 118},
    {24, EC_M, 914,  6,  73,  45,  14, 74,  46 },
    {24, EC_Q, 664,  11, 54,  24,  16, 55,  25 },
    {24, EC_H, 514,  30, 46,  16,  2,  47,  17 },
    {25, EC_L, 1276, 8,  132, 106, 4,  133, 107},
    {25, EC_M, 1000, 8,  75,  47,  13, 76,  48 },
    {25, EC_Q, 718,  7,  54,  24,  22, 55,  25 },
    {25, EC_H, 538,  22, 45,  15,  13, 46,  16 },
    {26, EC_L, 1370, 10, 142, 114, 2,  143, 115},
    {26, EC_M, 1062, 19, 74,  46,  4,  75,  47 },
    {26, EC_Q, 754,  28, 50,  22,  6,  51,  23 },
    {26, EC_H, 596,  33, 46,  16,  4,  47,  17 },
    {27, EC_L, 1468, 8,  152, 122, 4,  153, 123},
    {27, EC_M, 1128, 22, 73,  45,  3,  74,  46 },
    {27, EC_Q, 808,  8,  53,  23,  26, 54,  24 },
    {27, EC_H, 628,  12, 45,  15,  28, 46,  16 },
    {28, EC_L, 1531, 3,  147, 117, 10, 148, 118},
    {28, EC_M, 1193, 3,  73,  45,  23, 74,  46 },
    {28, EC_Q, 871,  4,  54,  24,  31, 55,  25 },
    {28, EC_H, 661,  11, 45,  15,  31, 46,  16 },
    {29, EC_L, 1631, 7,  146, 116, 7,  147, 117},
    {29, EC_M, 1267, 21, 73,  45,  7,  74,  46 },
    {29, EC_Q, 911,  1,  53,  23,  37, 54,  24 },
    {29, EC_H, 701,  19, 45,  15,  26, 46,  16 },
    {30, EC_L, 1735, 5,  145, 115, 10, 146, 116},
    {30, EC_M, 1373, 19, 75,  47,  10, 76,  48 },
    {30, EC_Q, 985,  15, 54,  24,  25, 55,  25 },
    {30, EC_H, 745,  23, 45,  15,  25, 46,  16 },
    {31, EC_L, 1843, 13, 145, 115, 3,  146, 116},
    {31, EC_M, 1455, 2,  74,  46,  29, 75,  47 },
    {31, EC_Q, 1033, 42, 54,  24,  1,  55,  25 },
    {31, EC_H, 793,  23, 45,  15,  28, 46,  16 },
    {32, EC_L, 1955, 17, 145, 115, 0,  0,   0  },
    {32, EC_M, 1541, 10, 74,  46,  23, 75,  47 },
    {32, EC_Q, 1115, 10, 54,  24,  35, 55,  25 },
    {32, EC_H, 845,  19, 45,  15,  35, 46,  16 },
    {33, EC_L, 2071, 17, 145, 115, 1,  146, 116},
    {33, EC_M, 1631, 14, 74,  46,  21, 75,  47 },
    {33, EC_Q, 1171, 29, 54,  24,  19, 55,  25 },
    {33, EC_H, 901,  11, 45,  15,  46, 46,  16 },
    {34, EC_L, 2191, 13, 145, 115, 6,  146, 116},
    {34, EC_M, 1725, 14, 74,  46,  23, 75,  47 },
    {34, EC_Q, 1231, 44, 54,  24,  7,  55,  25 },
    {34, EC_H, 961,  59, 46,  16,  1,  47,  17 },
    {35, EC_L, 2306, 12, 151, 121, 7,  152, 122},
    {35, EC_M, 1812, 12, 75,  47,  26, 76,  48 },
    {35, EC_Q, 1286, 39, 54,  24,  14, 55,  25 },
    {35, EC_H, 986,  22, 45,  15,  41, 46,  16 },
    {36, EC_L, 2434, 6,  151, 121, 14, 152, 122},
    {36, EC_M, 1914, 6,  75,  47,  34, 76,  48 },
    {36, EC_Q, 1354, 46, 54,  24,  10, 55,  25 },
    {36, EC_H, 1054, 2,  45,  15,  64, 46,  16 },
    {37, EC_L, 2566, 17, 152, 122, 4,  153, 123},
    {37, EC_M, 1992, 29, 74,  46,  14, 75,  47 },
    {37, EC_Q, 1426, 49, 54,  24,  10, 55,  25 },
    {37, EC_H, 1096, 24, 45,  15,  46, 46,  16 },
    {38, EC_L, 2702, 4,  152, 122, 18, 153, 123},
    {38, EC_M, 2102, 13, 74,  46,  32, 75,  47 },
    {38, EC_Q, 1502, 48, 54,  24,  14, 55,  25 },
    {38, EC_H, 1142, 42, 45,  15,  32, 46,  16 },
    {39, EC_L, 2812, 20, 147, 117, 4,  148, 118},
    {39, EC_M, 2216, 40, 75,  47,  7,  76,  48 },
    {39, EC_Q, 1582, 43, 54,  24,  22, 55,  25 },
    {39, EC_H, 1222, 10, 45,  15,  67, 46,  16 },
    {40, EC_L, 2956, 19, 148, 118, 6,  149, 119},
    {40, EC_M, 2334, 18, 75,  47,  31, 76,  48 },
    {40, EC_Q, 1666, 34, 54,  24,  34, 55,  25 },
    {40, EC_H, 1276, 20, 45,  15,  61, 46,  16 }
};

static const int ALIGNMENT_PATTERN_COORDS[QR_VERSION_COUNT][MAX_ALIGNMENT_COORDS] = {
    {0},
    {0},
    {6, 18},
    {6, 22},
    {6, 26},
    {6, 30},
    {6, 34},
    {6, 22, 38},
    {6, 24, 42},
    {6, 26, 46},
    {6, 28, 50},
    {6, 30, 54},
    {6, 32, 58},
    {6, 34, 62},
    {6, 26, 46, 66},
    {6, 26, 48, 70},
    {6, 26, 50, 74},
    {6, 30, 54, 78},
    {6, 30, 56, 82},
    {6, 30, 58, 86},
    {6, 34, 62, 90},
    {6, 28, 50, 72, 94},
    {6, 26, 50, 74, 98},
    {6, 30, 54, 78, 102},
    {6, 28, 54, 80, 106},
    {6, 32, 58, 84, 110},
    {6, 30, 58, 86, 114},
    {6, 34, 62, 90, 118},
    {6, 26, 50, 74, 98, 122},
    {6, 30, 54, 78, 102, 126},
    {6, 26, 52, 78, 104, 130},
    {6, 30, 56, 82, 108, 134},
    {6, 34, 60, 86, 112, 138},
    {6, 30, 58, 86, 114, 142},
    {6, 34, 62, 90, 118, 146},
    {6, 30, 54, 78, 102, 126, 150},
    {6, 24, 50, 76, 102, 128, 154},
    {6, 28, 54, 80, 106, 132, 158},
    {6, 32, 58, 84, 110, 136, 162},
    {6, 26, 54, 82, 110, 138, 166},
    {6, 30, 58, 86, 114, 142, 170}
};

static bool gf_initialized = false;
static uint8_t gf_ilog[512];
static uint8_t gf_log[256];

/**
 * @brief Initializes log and inverse log tables for Galois Field GF(2^8).
 * Primitive polynomial g(x) = x^8 + x^4 + x^3 + x^2 + 1 (0x11D) and primitive
 * element α = 2 are both used to populate the tables.
 * @see
 * https://people.computing.clemson.edu/~jmarty/papers/IntroToGaloisFieldsAndRSCoding.pdf
 */
static inline void initialize_gf_tables(void)
{
    if (gf_initialized)
        return;
    int x = 1;
    for (uint8_t i = 0; i < 255; ++i) {
        gf_ilog[i] = (uint8_t)x;
        gf_log[x] = i;
        x <<= 1;
        if (x & 0x100)
            x ^= 0x11D;
    }
    for (size_t i = 255; i < 512; ++i)
        gf_ilog[i] = gf_ilog[i - 255];
    gf_initialized = true;
}

static inline uint8_t gf_mul(uint8_t x, uint8_t y)
{
    if (0 == x || 0 == y)
        return 0;
    return gf_ilog[gf_log[x] + gf_log[y]];
}

static inline const uint8_t *compute_generator_poly(int ec_block_len)
{
    static uint8_t g[MAX_EC_CODEWORDS_PER_BLOCK + 1];
    g[0] = 1;
    for (int i = 0; i < ec_block_len; ++i) {
        uint8_t root = gf_ilog[i];
        g[i + 1] = gf_mul(g[i], root);
        for (int j = i; j > 0; --j)
            g[j] = g[j] ^ gf_mul(g[j - 1], root);
    }
    return g;
}

static inline void shift_ec_buffer(uint8_t *ec, int ec_len)
{
    for (int idx = 0; idx < ec_len - 1; ++idx)
        ec[idx] = ec[idx + 1];
    ec[ec_len - 1] = 0;
}

static inline void apply_rs_feedback(uint8_t *ec, int ec_len, const uint8_t *g, uint8_t feedback)
{
    if (0 == feedback)
        return;
    for (int idx = 0; idx < ec_len; ++idx)
        ec[idx] ^= gf_mul(feedback, g[idx + 1]);
}

static inline void encode_rs_block(const RSBlock *block, const uint8_t *g)
{
    for (int i = 0; i < block->ec_len; ++i)
        block->ec[i] = 0;
    for (int i = 0; i < block->data_len; ++i) {
        uint8_t feedback = block->data[i] ^ block->ec[0];
        shift_ec_buffer(block->ec, block->ec_len);
        apply_rs_feedback(block->ec, block->ec_len, g, feedback);
    }
}

static inline void generate_interleaved_codewords(const uint8_t *data_codewords, const VersionCapacity *vc)
{
    int total_blocks = vc->num_blocks_g1 + vc->num_blocks_g2;
    RSBlock blocks[MAX_BLOCKS];
    uint8_t ec_blocks_data[MAX_BLOCKS][MAX_EC_CODEWORDS_PER_BLOCK];
    int ec_len = vc->c_g1 - vc->k_g1;
    int max_data_len = (vc->num_blocks_g2 > 0) ? vc->k_g2 : vc->k_g1;
    int data_offset = 0;
    int b = 0;
    for (; b < vc->num_blocks_g1; ++b) {
        blocks[b].data_len = vc->k_g1;
        blocks[b].ec_len = ec_len;
        blocks[b].data = &data_codewords[data_offset];
        blocks[b].ec = ec_blocks_data[b];
        encode_rs_block(&blocks[b], compute_generator_poly(ec_len));
        data_offset += vc->k_g1;
    }
    for (; b < total_blocks; ++b) {
        blocks[b].data_len = vc->k_g2;
        blocks[b].ec_len = ec_len;
        blocks[b].data = &data_codewords[data_offset];
        blocks[b].ec = ec_blocks_data[b];
        encode_rs_block(&blocks[b], compute_generator_poly(ec_len));
        data_offset += vc->k_g2;
    }
    int len = 0;
    int total_data_cells = max_data_len * total_blocks;
    for (int i = 0; i < total_data_cells; ++i) {
        int col = i / total_blocks;
        int b_idx = i % total_blocks;
        if (col < blocks[b_idx].data_len)
            interleaved_codewords[len++] = blocks[b_idx].data[col];
    }
    int total_ec_cells = ec_len * total_blocks;
    for (int i = 0; i < total_ec_cells; ++i) {
        int col = i / total_blocks;
        int b_idx = i % total_blocks;
        interleaved_codewords[len++] = blocks[b_idx].ec[col];
    }
}

static inline void append_bits(int value, int bit_count)
{
    for (int i = bit_count - 1; i >= 0; --i) {
        int bit = (value >> i) & 1;
        int byte_idx = global_bit_offset / BITS_PER_BYTE;
        int bit_idx = (BITS_PER_BYTE - 1) - (global_bit_offset % BITS_PER_BYTE);
        if (bit)
            codeword_buffer[byte_idx] |= (1 << bit_idx);
        ++global_bit_offset;
    }
}

static inline int get_special_alpha_value(char c)
{
    for (int i = 0; NULL_TERMINATOR != SPECIAL_ALPHANUMERIC_CHARS[i]; ++i)
        if (SPECIAL_ALPHANUMERIC_CHARS[i] == c)
            return 36 + i;
    return -1;
}

static inline int char_to_alpha_value(char c)
{
    if (is_digit(c))
        return char_to_digit(c);
    if (is_uppercased_alpha(c))
        return c - 'A' + 10;
    return get_special_alpha_value(c);
}

static inline bool is_numeric(uint8_t c)
{
    return c >= '0' && c <= '9';
}

static inline bool is_valid_sjis_trailer(uint8_t b)
{
    if (b < SJIS_TRAILER_MIN || b > SJIS_TRAILER_MAX)
        return false;
    return SJIS_TRAILER_INVALID != b;
}

static inline bool is_kanji_char(const uint8_t *data, int i, int len)
{
    if (!kanji_mode_enabled || i + 1 >= len)
        return false;
    uint8_t lead_byte = data[i];
    uint8_t trail_byte = data[i + 1];
    if (!is_valid_sjis_trailer(trail_byte))
        return false;
    uint16_t val = (uint16_t)((lead_byte << 8) | trail_byte);
    bool is_block_1 = (val >= SJIS_KANJI_BLOCK_1_MIN && val <= SJIS_KANJI_BLOCK_1_MAX);
    bool is_block_2 = (val >= SJIS_KANJI_BLOCK_2_MIN && val <= SJIS_KANJI_BLOCK_2_MAX);
    return is_block_1 || is_block_2;
}

static inline int get_numeric_cci_bits(int version)
{
    if (version < VERSION_GROUP_2_START)
        return CCI_BITS_NUMERIC_V1_9;
    if (version < VERSION_GROUP_3_START)
        return CCI_BITS_NUMERIC_V10_26;
    return CCI_BITS_NUMERIC_V27_40;
}

static inline int get_alphanumeric_cci_bits(int version)
{
    if (version < VERSION_GROUP_2_START)
        return CCI_BITS_ALPHANUMERIC_V1_9;
    if (version < VERSION_GROUP_3_START)
        return CCI_BITS_ALPHANUMERIC_V10_26;
    return CCI_BITS_ALPHANUMERIC_V27_40;
}

static inline int get_byte_cci_bits(int version)
{
    if (version < VERSION_GROUP_2_START)
        return CCI_BITS_BYTE_V1_9;
    if (version < VERSION_GROUP_3_START)
        return CCI_BITS_BYTE_V10_26;
    return CCI_BITS_BYTE_V27_40;
}

static inline int get_kanji_cci_bits(int version)
{
    if (version < VERSION_GROUP_2_START)
        return CCI_BITS_KANJI_V1_9;
    if (version < VERSION_GROUP_3_START)
        return CCI_BITS_KANJI_V10_26;
    return CCI_BITS_KANJI_V27_40;
}

static inline int get_cci_bits(int mode, int version)
{
    if (NUMERIC_MODE_INDICATOR == mode)
        return get_numeric_cci_bits(version);
    if (ALPHANUMERIC_MODE_INDICATOR == mode)
        return get_alphanumeric_cci_bits(version);
    if (BYTE_MODE_INDICATOR == mode)
        return get_byte_cci_bits(version);
    if (KANJI_MODE_INDICATOR == mode)
        return get_kanji_cci_bits(version);
    return 0;
}

static inline int numeric_get_group_size(int remaining_digits)
{
    if (remaining_digits >= NUMERIC_GROUP_SIZE)
        return NUMERIC_GROUP_SIZE;
    return remaining_digits;
}

static inline int numeric_get_bit_count_for_group(int group_len)
{
    if (3 == group_len)
        return NUMERIC_GROUP_BITS_3;
    if (2 == group_len)
        return NUMERIC_GROUP_BITS_2;
    return NUMERIC_GROUP_BITS_1;
}

static inline void numeric_encode_segment_data(const uint8_t *const data, int len)
{
    for (int i = 0; i < len; i += NUMERIC_GROUP_SIZE) {
        int remaining_digits = len - i;
        int group_len = numeric_get_group_size(remaining_digits);
        int value = 0;
        for (int j = 0; j < group_len; ++j)
            value = (value * 10) + char_to_digit((char)data[i + j]);
        int bit_count = numeric_get_bit_count_for_group(group_len);
        append_bits(value, bit_count);
    }
}

static inline void alphanumeric_encode_segment_data(const uint8_t *data, int len)
{
    int val;
    for (int i = 0; i < len; i += 2) {
        if (i + 1 < len) {
            val = (char_to_alpha_value((char)data[i]) * ALPHA_PAIR_MULTIPLIER) + char_to_alpha_value((char)data[i + 1]);
            append_bits(val, ALPHA_PAIR_BITS);
        } else {
            val = char_to_alpha_value((char)data[i]);
            append_bits(val, ALPHA_SINGLE_BITS);
        }
    }
}

static inline void byte_encode_segment_data(const uint8_t *data, int len)
{
    for (int i = 0; i < len; ++i)
        append_bits((uint8_t)data[i], BITS_PER_BYTE);
}

static inline void kanji_encode_segment_data(const uint8_t *data, int len)
{
    uint16_t val;
    uint16_t compacted;
    uint8_t lead_byte;
    uint8_t trail_byte;
    for (int i = 0; i < len; ++i) {
        lead_byte = data[i * 2];
        trail_byte = data[(i * 2) + 1];
        val = (uint16_t)((lead_byte << 8) | trail_byte);
        if (val >= SJIS_KANJI_BLOCK_1_MIN && val <= SJIS_KANJI_BLOCK_1_MAX) {
            val -= SJIS_KANJI_BLOCK_1_MIN;
            compacted = ((val >> 8) * SJIS_KANJI_MULTIPLIER) + (val & LSB_MASK);
        } else if (val >= SJIS_KANJI_BLOCK_2_MIN && val <= SJIS_KANJI_BLOCK_2_MAX) {
            val -= SJIS_KANJI_BLOCK_2_OFFSET;
            compacted = ((val >> 8) * SJIS_KANJI_MULTIPLIER) + (val & LSB_MASK);
        } else {
            compacted = 0;
        }
        append_bits(compacted, KANJI_BITS_PER_CHAR);
    }
}

static inline int get_segment_header_bits(int mode, int version)
{
    return MODE_INDICATOR_BITS + get_cci_bits(mode, version);
}

static inline void relax_state(int *bits, uint8_t *trace, int state, int candidate_bits, uint8_t origin)
{
    if (candidate_bits < bits[state]) {
        bits[state] = candidate_bits;
        trace[state] = origin;
    }
}

static inline void relax_numeric_states(const int *previous, int *bits, uint8_t *trace, int segment_start_bits,
                                        uint8_t segment_origin)
{
    relax_state(bits, trace, STATE_NUMERIC_1, segment_start_bits + NUMERIC_GROUP_BITS_1, segment_origin);
    relax_state(bits, trace, STATE_NUMERIC_1, previous[STATE_NUMERIC_0] + NUMERIC_GROUP_BITS_1, STATE_NUMERIC_0);
    relax_state(bits, trace, STATE_NUMERIC_2, previous[STATE_NUMERIC_1] + NUMERIC_GROUP_BITS_2 - NUMERIC_GROUP_BITS_1,
                STATE_NUMERIC_1);
    relax_state(bits, trace, STATE_NUMERIC_0, previous[STATE_NUMERIC_2] + NUMERIC_GROUP_BITS_3 - NUMERIC_GROUP_BITS_2,
                STATE_NUMERIC_2);
}

static inline void relax_alphanumeric_states(const int *previous, int *bits, uint8_t *trace, int segment_start_bits,
                                             uint8_t segment_origin)
{
    relax_state(bits, trace, STATE_ALPHANUMERIC_1, segment_start_bits + ALPHA_SINGLE_BITS, segment_origin);
    relax_state(bits, trace, STATE_ALPHANUMERIC_1, previous[STATE_ALPHANUMERIC_0] + ALPHA_SINGLE_BITS,
                STATE_ALPHANUMERIC_0);
    relax_state(bits, trace, STATE_ALPHANUMERIC_0, previous[STATE_ALPHANUMERIC_1] + ALPHA_PAIR_BITS - ALPHA_SINGLE_BITS,
                STATE_ALPHANUMERIC_1);
}

static inline int find_cheapest_state(const int *bits)
{
    int cheapest = 0;
    for (int state = 1; state < STATE_COUNT; ++state)
        if (bits[state] < bits[cheapest])
            cheapest = state;
    return cheapest;
}

static inline int get_segment_length(int mode, int first_unit, int last_unit)
{
    if (BYTE_MODE_INDICATOR == mode)
        return unit_offsets[last_unit + 1] - unit_offsets[first_unit];
    return (last_unit - first_unit) + 1;
}

static inline void rebuild_segments(int unit_count, int final_state)
{
    num_segments = 0;
    int state = final_state;
    int last_unit = unit_count - 1;
    for (int unit = unit_count - 1; unit >= 0; --unit) {
        uint8_t origin = segmentation_trace[unit][state];
        if (0 == (origin & NEW_SEGMENT_FLAG)) {
            state = origin;
            continue;
        }
        if (num_segments >= MAX_SEGMENTS)
            return;
        int mode = STATE_MODES[state];
        segments[num_segments].mode = mode;
        segments[num_segments].start = unit_offsets[unit];
        segments[num_segments].len = get_segment_length(mode, unit, last_unit);
        ++num_segments;
        state = origin & (uint8_t)~NEW_SEGMENT_FLAG;
        last_unit = unit - 1;
    }
    for (int left = 0, right = num_segments - 1; left < right; ++left, --right) {
        QRSegment swapped = segments[left];
        segments[left] = segments[right];
        segments[right] = swapped;
    }
}

static inline int segment_optimally(const uint8_t *data, int len, int version, bool rebuild)
{
    int bits[STATE_COUNT];
    for (int state = 0; state < STATE_COUNT; ++state)
        bits[state] = UNREACHABLE_BITS;
    int cheapest_bits = 0;
    uint8_t cheapest_origin = STATE_COUNT;
    int unit_count = 0;
    for (int i = 0; i < len && unit_count < MAX_QR_INPUT_LEN;) {
        bool is_kanji = is_kanji_char(data, i, len);
        int unit_len = is_kanji ? 2 : 1;
        int next_bits[STATE_COUNT];
        uint8_t *trace = segmentation_trace[unit_count];
        for (int state = 0; state < STATE_COUNT; ++state)
            next_bits[state] = UNREACHABLE_BITS;
        uint8_t segment_origin = (uint8_t)(cheapest_origin | NEW_SEGMENT_FLAG);
        if (!is_kanji && is_numeric(data[i]))
            relax_numeric_states(bits, next_bits, trace,
                                 cheapest_bits + get_segment_header_bits(NUMERIC_MODE_INDICATOR, version),
                                 segment_origin);
        if (!is_kanji && -1 != char_to_alpha_value((char)data[i]))
            relax_alphanumeric_states(bits, next_bits, trace,
                                      cheapest_bits + get_segment_header_bits(ALPHANUMERIC_MODE_INDICATOR, version),
                                      segment_origin);
        int byte_bits = unit_len * BITS_PER_BYTE;
        relax_state(next_bits, trace, STATE_BYTE,
                    cheapest_bits + get_segment_header_bits(BYTE_MODE_INDICATOR, version) + byte_bits, segment_origin);
        relax_state(next_bits, trace, STATE_BYTE, bits[STATE_BYTE] + byte_bits, STATE_BYTE);
        if (is_kanji) {
            relax_state(next_bits, trace, STATE_KANJI,
                        cheapest_bits + get_segment_header_bits(KANJI_MODE_INDICATOR, version) + KANJI_BITS_PER_CHAR,
                        segment_origin);
            relax_state(next_bits, trace, STATE_KANJI, bits[STATE_KANJI] + KANJI_BITS_PER_CHAR, STATE_KANJI);
        }
        for (int state = 0; state < STATE_COUNT; ++state)
            bits[state] = next_bits[state];
        int cheapest_state = find_cheapest_state(bits);
        cheapest_bits = bits[cheapest_state];
        cheapest_origin = (uint8_t)cheapest_state;
        unit_offsets[unit_count] = i;
        ++unit_count;
        i += unit_len;
    }
    unit_offsets[unit_count] = len;
    if (rebuild) {
        num_segments = 0;
        if (unit_count > 0)
            rebuild_segments(unit_count, cheapest_origin);
    }
    return cheapest_bits;
}

static inline int calculate_total_bits(const uint8_t *data, int len, int version, bool rebuild)
{
    int eci_bits = requires_utf8_eci ? MODE_INDICATOR_BITS + ECI_DESIGNATOR_BITS : 0;
    return eci_bits + segment_optimally(data, len, version, rebuild);
}

static inline const VersionCapacity *determine_version_and_segment(const uint8_t *data, int len,
                                                                   ErrorCorrectionLevel target_ec_level)
{
    for (int i = 0; i < VERSION_CAPACITY_LEN; ++i) {
        if (VERSION_CAPACITIES[i].ec_level == target_ec_level) {
            int version = VERSION_CAPACITIES[i].version;
            int capacity_bits = VERSION_CAPACITIES[i].data_codewords * BITS_PER_BYTE;
            if (calculate_total_bits(data, len, version, false) <= capacity_bits) {
                calculate_total_bits(data, len, version, true);
                return &VERSION_CAPACITIES[i];
            }
        }
    }
    return NULL;
}

static inline void append_terminator(int target_codewords)
{
    int max_capacity_bits = target_codewords * BITS_PER_BYTE;
    int remaining_bits = max_capacity_bits - global_bit_offset;
    int terminator_len = (remaining_bits > MAX_TERMINATOR_LENGTH) ? MAX_TERMINATOR_LENGTH : remaining_bits;
    append_bits(0, terminator_len);
}

static inline void append_padding_bits(void)
{
    int padding_bits = (BITS_PER_BYTE - (global_bit_offset % BITS_PER_BYTE)) % BITS_PER_BYTE;
    append_bits(0, padding_bits);
}

static inline void append_pad_codewords(int target_codewords)
{
    int pad_bytes_needed = target_codewords - (global_bit_offset / BITS_PER_BYTE);
    for (int i = 0; i < pad_bytes_needed; ++i)
        append_bits(PAD_PATTERN[i % 2], BITS_PER_BYTE);
}

static inline int get_version_modules(int version)
{
    return VERSION_MODULES_BASE + (VERSION_MODULES_STEP * version);
}

static inline int get_format_info(ErrorCorrectionLevel ec_level, int mask_pattern)
{
    int format_data = (EC_FORMAT_BITS[ec_level] << 3) | mask_pattern;
    int bch_remainder = format_data << FORMAT_INFO_BCH_BITS;
    for (int i = FORMAT_INFO_DATA_BITS - 1; i >= 0; --i) {
        int current_msb = i + FORMAT_INFO_BCH_BITS;
        if ((bch_remainder >> current_msb) & 1)
            bch_remainder ^= (FORMAT_INFO_POLY << i);
    }
    return ((format_data << FORMAT_INFO_BCH_BITS) | bch_remainder) ^ FORMAT_INFO_MASK_PATTERN;
}

static inline int get_version_info(int version)
{
    int bch_remainder = version << VERSION_INFO_BCH_BITS;
    for (int i = VERSION_INFO_DATA_BITS - 1; i >= 0; --i) {
        int current_msb = i + VERSION_INFO_BCH_BITS;
        if ((bch_remainder >> current_msb) & 1)
            bch_remainder ^= (VERSION_INFO_POLY << i);
    }
    return (version << VERSION_INFO_BCH_BITS) | bch_remainder;
}

static inline bool is_overlapping_finder_pattern(int row, int col, int version_modules)
{
    if (row < FINDER_PATTERN_AREA_SIZE && col < FINDER_PATTERN_AREA_SIZE)
        return true;
    if (row < FINDER_PATTERN_AREA_SIZE && col >= version_modules - FINDER_PATTERN_AREA_SIZE)
        return true;
    if (row >= version_modules - FINDER_PATTERN_AREA_SIZE && col < FINDER_PATTERN_AREA_SIZE)
        return true;
    return false;
}

static inline bool is_in_timing_range(int val, int version_modules)
{
    if (val < FINDER_PATTERN_AREA_SIZE)
        return false;
    if (val > version_modules - TIMING_PATTERN_END_MARGIN)
        return false;
    return true;
}

static inline bool is_inside_alignment_box(int row, int col, int center_row, int center_col)
{
    if (row < center_row - ALIGNMENT_PATTERN_CENTER_OFFSET)
        return false;
    if (row > center_row + ALIGNMENT_PATTERN_CENTER_OFFSET)
        return false;
    if (col < center_col - ALIGNMENT_PATTERN_CENTER_OFFSET)
        return false;
    if (col > center_col + ALIGNMENT_PATTERN_CENTER_OFFSET)
        return false;
    return true;
}

static inline int get_alignment_coords_count(const int *coords)
{
    int count = 0;
    while (count < MAX_ALIGNMENT_COORDS && 0 != coords[count])
        ++count;
    return count;
}

static inline bool is_overlapping_format_info(int row, int col, int version_modules)
{
    if (FORMAT_INFO_COORD == row)
        return col <= FORMAT_INFO_COORD || col >= version_modules - FINDER_PATTERN_AREA_SIZE;
    if (FORMAT_INFO_COORD == col)
        return row <= FORMAT_INFO_COORD || row >= version_modules - FINDER_PATTERN_AREA_SIZE;
    return false;
}

static inline bool is_overlapping_timing_pattern(int row, int col, int version_modules)
{
    if (TIMING_PATTERN_COORD == row)
        return is_in_timing_range(col, version_modules);
    if (TIMING_PATTERN_COORD == col)
        return is_in_timing_range(row, version_modules);
    return false;
}

static inline bool is_overlapping_version_info(int row, int col, int version, int version_modules)
{
    if (version < VERSION_INFO_MIN_VERSION)
        return false;
    if (row <= VERSION_INFO_MAX_COORD && col >= version_modules - VERSION_INFO_EDGE_OFFSET)
        return true;
    if (row >= version_modules - VERSION_INFO_EDGE_OFFSET && col <= VERSION_INFO_MAX_COORD)
        return true;
    return false;
}

static inline bool is_overlapping_alignment_pattern(int row, int col, int version, int version_modules)
{
    if (NO_ALIGNMENT_VERSION == version)
        return false;
    const int *coords = ALIGNMENT_PATTERN_COORDS[version];
    int num_coords = get_alignment_coords_count(coords);
    for (int i = 0; i < num_coords; ++i) {
        for (int j = 0; j < num_coords; ++j) {
            int center_row = coords[i];
            int center_col = coords[j];
            if (is_overlapping_finder_pattern(center_row, center_col, version_modules))
                continue;
            if (is_inside_alignment_box(row, col, center_row, center_col))
                return true;
        }
    }
    return false;
}

static inline bool is_reserved_position(int row, int col, int version, int version_modules)
{
    if (is_overlapping_finder_pattern(row, col, version_modules))
        return true;
    if (is_overlapping_format_info(row, col, version_modules))
        return true;
    if (is_overlapping_timing_pattern(row, col, version_modules))
        return true;
    if (is_overlapping_version_info(row, col, version, version_modules))
        return true;
    if (is_overlapping_alignment_pattern(row, col, version, version_modules))
        return true;
    return false;
}

static inline bool mask_rule_0(int i, int j)
{
    return (i + j) % 2 == 0;
}

static inline bool mask_rule_1(int i, int _)
{
    return i % 2 == 0;
}

static inline bool mask_rule_2(int _, int j)
{
    return j % 3 == 0;
}

static inline bool mask_rule_3(int i, int j)
{
    return (i + j) % 3 == 0;
}

static inline bool mask_rule_4(int i, int j)
{
    return (i / 2 + j / 3) % 2 == 0;
}

static inline bool mask_rule_5(int i, int j)
{
    return (i * j % 2) + (i * j % 3) == 0;
}

static inline bool mask_rule_6(int i, int j)
{
    return (i * j % 2 + i * j % 3) % 2 == 0;
}

static inline bool mask_rule_7(int i, int j)
{
    return ((i + j) % 2 + i * j % 3) % 2 == 0;
}

static const MaskEvaluator MASK_EVALUATORS[8] = {mask_rule_0, mask_rule_1, mask_rule_2, mask_rule_3,
                                                 mask_rule_4, mask_rule_5, mask_rule_6, mask_rule_7};

static inline bool evaluate_mask_condition(int mask_pattern, int i, int j)
{
    if (mask_pattern < 0 || mask_pattern > 7)
        return false;
    return MASK_EVALUATORS[mask_pattern](i, j);
}

static inline QRZigZag zigzag_create(int grid_dim, int version)
{
    return (QRZigZag){.grid_dim = grid_dim,
                      .version = version,
                      .col = grid_dim - 1,
                      .dir = DIRECTION_UP,
                      .step_row = 0,
                      .step_col = 0};
}

static inline bool next_zigzag_coord(QRZigZag *zz, int *out_y, int *out_x)
{
    while (zz->col > 0) {
        if (TIMING_PATTERN_COORD == zz->col)
            --zz->col;
        int module_y = (DIRECTION_UP == zz->dir) ? (zz->grid_dim - 1 - zz->step_row) : zz->step_row;
        int module_x = zz->col - zz->step_col;
        bool is_valid = !is_reserved_position(module_y, module_x, zz->version, zz->grid_dim);
        ++zz->step_col;
        zz->step_row += (zz->step_col / 2);
        zz->step_col %= 2;
        if (zz->step_row == zz->grid_dim) {
            zz->step_row = 0;
            zz->dir = -zz->dir;
            zz->col -= 2;
        }
        if (is_valid) {
            *out_y = module_y;
            *out_x = module_x;
            return true;
        }
    }
    return false;
}

static inline void plot_eval_finder_pattern(int row_offset, int col_offset, int grid_size)
{
    int start_row = MATH_MAX(0, row_offset - 1);
    int end_row = MATH_MIN(grid_size - 1, row_offset + 7);
    int start_col = MATH_MAX(0, col_offset - 1);
    int end_col = MATH_MIN(grid_size - 1, col_offset + 7);
    for (int absolute_row = start_row; absolute_row <= end_row; ++absolute_row) {
        for (int absolute_col = start_col; absolute_col <= end_col; ++absolute_col) {
            int local_row = absolute_row - row_offset;
            int local_col = absolute_col - col_offset;
            int center_row = 3;
            int center_col = 3;
            int row_distance = MATH_ABS(local_row - center_row);
            int col_distance = MATH_ABS(local_col - center_col);
            int ring_distance = MATH_MAX(row_distance, col_distance);
            bool is_light_ring = (4 == ring_distance || 2 == ring_distance);
            eval_base_grid[absolute_row][absolute_col] = is_light_ring ? 0 : 1;
        }
    }
}

static inline void plot_eval_timing_patterns(int size)
{
    for (int i = FINDER_PATTERN_AREA_SIZE; i < size - FINDER_PATTERN_AREA_SIZE; ++i) {
        eval_base_grid[TIMING_PATTERN_COORD][i] = (i % 2 == 0) ? 1 : 0;
        eval_base_grid[i][TIMING_PATTERN_COORD] = (i % 2 == 0) ? 1 : 0;
    }
}

static inline void plot_single_alignment_pattern(int center_row, int center_col)
{
    for (int row = center_row - ALIGNMENT_PATTERN_CENTER_OFFSET; row <= center_row + ALIGNMENT_PATTERN_CENTER_OFFSET;
         ++row) {
        for (int col = center_col - ALIGNMENT_PATTERN_CENTER_OFFSET;
             col <= center_col + ALIGNMENT_PATTERN_CENTER_OFFSET; ++col) {
            int row_distance = MATH_ABS(row - center_row);
            int col_distance = MATH_ABS(col - center_col);
            int ring_distance = MATH_MAX(row_distance, col_distance);
            eval_base_grid[row][col] = (1 != ring_distance) ? 1 : 0;
        }
    }
}

static inline void plot_eval_alignment_patterns(int version, int grid_size)
{
    if (NO_ALIGNMENT_VERSION == version)
        return;
    const int *alignment_coords = ALIGNMENT_PATTERN_COORDS[version];
    int coord_count = get_alignment_coords_count(alignment_coords);
    for (int row = 0; row < coord_count; ++row) {
        for (int col = 0; col < coord_count; ++col) {
            int center_row = alignment_coords[row];
            int center_col = alignment_coords[col];
            if (!is_overlapping_finder_pattern(center_row, center_col, grid_size))
                plot_single_alignment_pattern(center_row, center_col);
        }
    }
}

static inline void plot_eval_version_info(int version, int size)
{
    if (version < VERSION_INFO_MIN_VERSION)
        return;
    int version_bits = get_version_info(version);
    for (int i = 0; i < VERSION_INFO_BITS; ++i) {
        uint8_t bit = (uint8_t)((version_bits >> i) & 1);
        int vi_row = i / 3;
        int vi_col = i % 3;
        eval_base_grid[vi_row][size - VERSION_INFO_EDGE_OFFSET + vi_col] = bit;
        eval_base_grid[size - VERSION_INFO_EDGE_OFFSET + vi_col][vi_row] = bit;
    }
}

static inline void build_base_grid(const QRContext *ctx)
{
    for (int r = 0; r < ctx->grid_dim; ++r)
        for (int c = 0; c < ctx->grid_dim; ++c)
            eval_base_grid[r][c] = 0;
    plot_eval_finder_pattern(0, 0, ctx->grid_dim);
    plot_eval_finder_pattern(0, ctx->grid_dim - FINDER_PATTERN_SIZE, ctx->grid_dim);
    plot_eval_finder_pattern(ctx->grid_dim - FINDER_PATTERN_SIZE, 0, ctx->grid_dim);
    plot_eval_timing_patterns(ctx->grid_dim);
    plot_eval_alignment_patterns(ctx->version, ctx->grid_dim);
    plot_eval_version_info(ctx->version, ctx->grid_dim);
}

static inline int calculate_consecutive_penalty(int consecutive_count)
{
    return (consecutive_count >= 5) ? (PENALTY_N1 + (consecutive_count - 5)) : 0;
}

static inline int score_penalty_rule_1(int grid_dim)
{
    int penalty = 0;
    for (int i = 0; i < grid_dim; ++i) {
        int consecutive_row_modules = 1;
        int consecutive_col_modules = 1;
        for (int j = 1; j < grid_dim; ++j) {
            if (eval_grid[i][j] != eval_grid[i][j - 1]) {
                penalty += calculate_consecutive_penalty(consecutive_row_modules);
                consecutive_row_modules = 1;
            } else {
                ++consecutive_row_modules;
            }
            if (eval_grid[j][i] != eval_grid[j - 1][i]) {
                penalty += calculate_consecutive_penalty(consecutive_col_modules);
                consecutive_col_modules = 1;
            } else {
                ++consecutive_col_modules;
            }
        }
        penalty += calculate_consecutive_penalty(consecutive_row_modules);
        penalty += calculate_consecutive_penalty(consecutive_col_modules);
    }
    return penalty;
}

static inline bool is_solid_2x2_block(int row, int col)
{
    int block_sum =
        eval_grid[row][col] + eval_grid[row][col + 1] + eval_grid[row + 1][col] + eval_grid[row + 1][col + 1];
    return (0 == block_sum || 4 == block_sum);
}

static inline int score_penalty_rule_2(int grid_size)
{
    int penalty = 0;
    for (int row = 0; row < grid_size - 1; ++row)
        for (int col = 0; col < grid_size - 1; ++col)
            if (is_solid_2x2_block(row, col))
                penalty += PENALTY_N2;
    return penalty;
}

static inline int get_module_color(int row, int col, int grid_size)
{
    if (row < 0)
        return 0;
    if (row >= grid_size)
        return 0;
    if (col < 0)
        return 0;
    if (col >= grid_size)
        return 0;
    return eval_grid[row][col];
}

static inline bool is_horizontal_penalty_3(int row, int col, int grid_size)
{
    for (int k = 0; k < 7; ++k)
        if (PENALTY_RULE_3_PATTERN[k] != eval_grid[row][col + k])
            return false;
    int before_sum = 0;
    int after_sum = 0;
    for (int k = 1; k <= 4; ++k) {
        before_sum += get_module_color(row, col - k, grid_size);
        after_sum += get_module_color(row, col + 6 + k, grid_size);
    }
    return (0 == before_sum) || (0 == after_sum);
}

static inline bool is_vertical_penalty_3(int row, int col, int grid_size)
{
    for (int k = 0; k < 7; ++k)
        if (PENALTY_RULE_3_PATTERN[k] != eval_grid[row + k][col])
            return false;
    int before_sum = 0;
    int after_sum = 0;
    for (int k = 1; k <= 4; ++k) {
        before_sum += get_module_color(row - k, col, grid_size);
        after_sum += get_module_color(row + 6 + k, col, grid_size);
    }
    return (0 == before_sum) || (0 == after_sum);
}

static inline int score_penalty_rule_3(int grid_size)
{
    int penalty = 0;
    for (int i = 0; i < grid_size; ++i) {
        for (int j = 0; j < grid_size - 6; ++j) {
            if (is_horizontal_penalty_3(i, j, grid_size))
                penalty += PENALTY_N3;
            if (is_vertical_penalty_3(j, i, grid_size))
                penalty += PENALTY_N3;
        }
    }
    return penalty;
}

static inline int score_penalty_rule_4(int grid_size)
{
    int total_dark_modules = 0;
    int total_modules = grid_size * grid_size;
    for (int row = 0; row < grid_size; ++row)
        for (int col = 0; col < grid_size; ++col)
            if (1 == eval_grid[row][col])
                ++total_dark_modules;
    int dark_percentage = (total_dark_modules * 100) / total_modules;
    int lower_bound_percent = (dark_percentage / 5) * 5;
    int upper_bound_percent = lower_bound_percent + 5;
    int abs_diff_lower = MATH_ABS(lower_bound_percent - 50);
    int abs_diff_upper = MATH_ABS(upper_bound_percent - 50);
    int min_deviation = MATH_MIN(abs_diff_lower, abs_diff_upper);
    return (min_deviation / 5) * PENALTY_N4;
}

static inline void plot_eval_format_info(const QRContext *ctx)
{
    int format_bits = get_format_info(ctx->ec_level, ctx->mask_pattern);
    eval_grid[ctx->grid_dim - 8][FORMAT_INFO_COORD] = 1;
    for (int i = 0; i < FORMAT_INFO_BITS; ++i) {
        uint8_t bit = (uint8_t)((format_bits >> i) & 1);
        int row_1 = FORMAT_INFO_ROW[i];
        int col_1 = FORMAT_INFO_COL[i];
        eval_grid[row_1][col_1] = bit;
        int row_2, col_2;
        if (i < 8) {
            row_2 = FORMAT_INFO_COORD;
            col_2 = ctx->grid_dim - 1 - i;
        } else {
            row_2 = ctx->grid_dim - FORMAT_INFO_BITS + i;
            col_2 = FORMAT_INFO_COORD;
        }
        eval_grid[row_2][col_2] = bit;
    }
}

static inline void plot_eval_data_codewords(const QRContext *ctx)
{
    int total_codewords = (ctx->vc->num_blocks_g1 * ctx->vc->c_g1) + (ctx->vc->num_blocks_g2 * ctx->vc->c_g2);
    int total_bits = total_codewords * BITS_PER_BYTE;
    int placed_bits = 0;
    int row, col;
    QRZigZag zz = zigzag_create(ctx->grid_dim, ctx->version);
    while (next_zigzag_coord(&zz, &row, &col)) {
        bool is_dark_module = false;
        if (placed_bits < total_bits) {
            int byte_idx = placed_bits / BITS_PER_BYTE;
            int bit_idx = (BITS_PER_BYTE - 1) - (placed_bits % BITS_PER_BYTE);
            is_dark_module = (interleaved_codewords[byte_idx] >> bit_idx) & 1;
        }
        if (evaluate_mask_condition(ctx->mask_pattern, row, col))
            is_dark_module = !is_dark_module;
        eval_grid[row][col] = is_dark_module ? 1 : 0;
        ++placed_bits;
    }
}

static inline void populate_eval_grid(const QRContext *ctx)
{
    for (int row = 0; row < ctx->grid_dim; ++row)
        for (int col = 0; col < ctx->grid_dim; ++col)
            eval_grid[row][col] = eval_base_grid[row][col];
    plot_eval_format_info(ctx);
    plot_eval_data_codewords(ctx);
}

static inline int score_mask(QRContext *ctx)
{
    populate_eval_grid(ctx);
    return score_penalty_rule_1(ctx->grid_dim) + score_penalty_rule_2(ctx->grid_dim) +
           score_penalty_rule_3(ctx->grid_dim) + score_penalty_rule_4(ctx->grid_dim);
}

static inline int find_optimal_mask(QRContext *ctx)
{
    int optimal_mask = 0;
    int min_penalty = INT32_MAX;
    for (int mask_idx = 0; mask_idx < 8; ++mask_idx) {
        ctx->mask_pattern = mask_idx;
        int current_penalty = score_mask(ctx);
        if (current_penalty < min_penalty) {
            min_penalty = current_penalty;
            optimal_mask = mask_idx;
        }
    }
    return optimal_mask;
}

static inline void apply_mask_to_codewords(const QRContext *ctx, int mask)
{
    int total_codewords = (ctx->vc->num_blocks_g1 * ctx->vc->c_g1) + (ctx->vc->num_blocks_g2 * ctx->vc->c_g2);
    int total_bits = total_codewords * BITS_PER_BYTE;
    int placed_bits = 0;
    int row, col;
    QRZigZag zz = zigzag_create(ctx->grid_dim, ctx->version);
    while (placed_bits < total_bits && next_zigzag_coord(&zz, &row, &col)) {
        if (evaluate_mask_condition(mask, row, col)) {
            int byte_idx = placed_bits / BITS_PER_BYTE;
            int bit_idx = 7 - (placed_bits % BITS_PER_BYTE);
            interleaved_codewords[byte_idx] ^= (1 << bit_idx);
        }
        ++placed_bits;
    }
}

static inline int apply_best_mask(QRContext *ctx)
{
    build_base_grid(ctx);
    int mask = find_optimal_mask(ctx);
    apply_mask_to_codewords(ctx, mask);
    return mask;
}

static inline void emplace_finder_pattern(Canvas *c, int x, int y)
{
    canvas_stroke_rect(c, x, y, FINDER_PATTERN_SIZE * module_size, FINDER_PATTERN_SIZE * module_size, module_size,
                       C_BLACK);
    canvas_fill_rect(c, x + (FINDER_PATTERN_INNER_OFFSET * module_size),
                     y + (FINDER_PATTERN_INNER_OFFSET * module_size), FINDER_PATTERN_INNER_SIZE * module_size,
                     FINDER_PATTERN_INNER_SIZE * module_size, C_BLACK);
}

static inline void emplace_finder_patterns(const QRContext *ctx)
{
    int top_left_x = ctx->quiet_zone_width;
    int top_left_y = ctx->quiet_zone_width;
    emplace_finder_pattern(ctx->canvas, top_left_x, top_left_y);
    int top_right_x = ctx->quiet_zone_width + ((ctx->grid_dim - FINDER_PATTERN_SIZE) * module_size);
    int top_right_y = ctx->quiet_zone_width;
    emplace_finder_pattern(ctx->canvas, top_right_x, top_right_y);
    int bottom_left_x = ctx->quiet_zone_width;
    int bottom_left_y = ctx->quiet_zone_width + ((ctx->grid_dim - FINDER_PATTERN_SIZE) * module_size);
    emplace_finder_pattern(ctx->canvas, bottom_left_x, bottom_left_y);
}

static inline void emplace_timing_patterns(const QRContext *ctx)
{
    for (int i = FINDER_PATTERN_AREA_SIZE; i <= ctx->grid_dim - TIMING_PATTERN_END_MARGIN; ++i) {
        uint32_t color = (i % 2 == 0) ? C_BLACK : C_WHITE;
        canvas_fill_rect(ctx->canvas, ctx->quiet_zone_width + (i * module_size),
                         ctx->quiet_zone_width + (TIMING_PATTERN_COORD * module_size), module_size, module_size, color);
        canvas_fill_rect(ctx->canvas, ctx->quiet_zone_width + (TIMING_PATTERN_COORD * module_size),
                         ctx->quiet_zone_width + (i * module_size), module_size, module_size, color);
    }
}

static inline void emplace_alignment_pattern(Canvas *c, int cx, int cy, int quiet_zone_width)
{
    int box_x = quiet_zone_width + ((cx - ALIGNMENT_PATTERN_CENTER_OFFSET) * module_size);
    int box_y = quiet_zone_width + ((cy - ALIGNMENT_PATTERN_CENTER_OFFSET) * module_size);
    canvas_stroke_rect(c, box_x, box_y, ALIGNMENT_PATTERN_SIZE * module_size, ALIGNMENT_PATTERN_SIZE * module_size,
                       module_size, C_BLACK);
    canvas_fill_rect(c, box_x + (ALIGNMENT_PATTERN_CENTER_OFFSET * module_size),
                     box_y + (ALIGNMENT_PATTERN_CENTER_OFFSET * module_size), module_size, module_size, C_BLACK);
}

static inline void emplace_alignment_patterns(const QRContext *ctx)
{
    if (NO_ALIGNMENT_VERSION == ctx->version)
        return;
    const int *coords = ALIGNMENT_PATTERN_COORDS[ctx->version];
    int num_coords = get_alignment_coords_count(coords);
    for (int i = 0; i < num_coords; ++i) {
        for (int j = 0; j < num_coords; ++j) {
            int row = coords[i];
            int col = coords[j];
            if (is_overlapping_finder_pattern(row, col, ctx->grid_dim))
                continue;
            emplace_alignment_pattern(ctx->canvas, col, row, ctx->quiet_zone_width);
        }
    }
}

static inline void emplace_format_info(const QRContext *ctx)
{
    int format_bits = get_format_info(ctx->ec_level, ctx->mask_pattern);
    int dark_x = ctx->quiet_zone_width + (FORMAT_INFO_COORD * module_size);
    int dark_y = ctx->quiet_zone_width + ((ctx->grid_dim - FORMAT_INFO_COORD) * module_size);
    canvas_fill_rect(ctx->canvas, dark_x, dark_y, module_size, module_size, C_BLACK);
    for (int i = 0; i < FORMAT_INFO_BITS; ++i) {
        uint8_t bit = (uint8_t)((format_bits >> i) & 1);
        uint32_t color = bit ? C_BLACK : C_WHITE;
        int x1 = FORMAT_INFO_COL[i];
        int y1 = FORMAT_INFO_ROW[i];
        int x2, y2;
        if (i < 8) {
            x2 = ctx->grid_dim - 1 - i;
            y2 = FORMAT_INFO_COORD;
        } else {
            x2 = FORMAT_INFO_COORD;
            y2 = ctx->grid_dim - FORMAT_INFO_BITS + i;
        }
        int top_left_x = ctx->quiet_zone_width + (x1 * module_size);
        int top_left_y = ctx->quiet_zone_width + (y1 * module_size);
        canvas_fill_rect(ctx->canvas, top_left_x, top_left_y, module_size, module_size, color);
        int split_x = ctx->quiet_zone_width + (x2 * module_size);
        int split_y = ctx->quiet_zone_width + (y2 * module_size);
        canvas_fill_rect(ctx->canvas, split_x, split_y, module_size, module_size, color);
    }
}

static inline void emplace_version_info(const QRContext *ctx)
{
    if (ctx->version < VERSION_INFO_MIN_VERSION)
        return;
    int version_bits = get_version_info(ctx->version);
    for (int i = 0; i < VERSION_INFO_BITS; ++i) {
        uint8_t bit = (uint8_t)((version_bits >> i) & 1);
        uint32_t color = bit ? C_BLACK : C_WHITE;
        int vi_row = i / 3;
        int vi_col = i % 3;
        int top_right_x = ctx->grid_dim - VERSION_INFO_EDGE_OFFSET + vi_col;
        int top_right_y = vi_row;
        canvas_fill_rect(ctx->canvas, ctx->quiet_zone_width + (top_right_x * module_size),
                         ctx->quiet_zone_width + (top_right_y * module_size), module_size, module_size, color);
        int bottom_left_x = vi_row;
        int bottom_left_y = ctx->grid_dim - VERSION_INFO_EDGE_OFFSET + vi_col;
        canvas_fill_rect(ctx->canvas, ctx->quiet_zone_width + (bottom_left_x * module_size),
                         ctx->quiet_zone_width + (bottom_left_y * module_size), module_size, module_size, color);
    }
}

static inline void emplace_codewords(const QRContext *ctx)
{
    int total_codewords = (ctx->vc->num_blocks_g1 * ctx->vc->c_g1) + (ctx->vc->num_blocks_g2 * ctx->vc->c_g2);
    int total_bits = total_codewords * BITS_PER_BYTE;
    int placed_bits = 0;
    int row, col;
    QRZigZag zz = zigzag_create(ctx->grid_dim, ctx->version);
    while (next_zigzag_coord(&zz, &row, &col)) {
        bool is_dark_module;
        bool is_padding_remainder = placed_bits >= total_bits;
        if (is_padding_remainder)
            is_dark_module = evaluate_mask_condition(ctx->mask_pattern, row, col);
        else {
            int byte_index = placed_bits / BITS_PER_BYTE;
            int bit_within_byte = (BITS_PER_BYTE - 1) - (placed_bits % BITS_PER_BYTE);
            is_dark_module = (interleaved_codewords[byte_index] >> bit_within_byte) & 1;
        }
        uint32_t module_color = is_dark_module ? C_BLACK : C_WHITE;
        canvas_fill_rect(ctx->canvas, ctx->quiet_zone_width + (col * module_size),
                         ctx->quiet_zone_width + (row * module_size), module_size, module_size, module_color);
        ++placed_bits;
    }
}

static inline int decode_utf8(const char *str, int *i, uint32_t *out_code_point)
{
    uint8_t lead_byte = (uint8_t)str[*i];
    uint32_t lead_payload;
    uint32_t continuation_1_payload;
    uint32_t continuation_2_payload;
    uint32_t continuation_3_payload;
    bool is_single_byte_ascii = (lead_byte <= UTF8_1_BYTE_MAX);
    bool is_two_byte_sequence = ((lead_byte & UTF8_2_BYTE_MASK) == UTF8_2_BYTE_PREFIX);
    bool is_three_byte_sequence = ((lead_byte & UTF8_3_BYTE_MASK) == UTF8_3_BYTE_PREFIX);
    bool is_four_byte_sequence = ((lead_byte & UTF8_4_BYTE_MASK) == UTF8_4_BYTE_PREFIX);
    if (is_single_byte_ascii) {
        *out_code_point = (uint32_t)lead_byte;
        ++(*i);
        return 1;
    }
    if (is_two_byte_sequence) {
        lead_payload = (uint32_t)(lead_byte & UTF8_2_BYTE_DATA_MASK);
        continuation_1_payload = (uint32_t)(str[*i + 1] & UTF8_CONTINUATION_MASK);
        *out_code_point = (lead_payload << 6) | continuation_1_payload;
        (*i) += 2;
        return 2;
    }
    if (is_three_byte_sequence) {
        lead_payload = (uint32_t)(lead_byte & UTF8_3_BYTE_DATA_MASK);
        continuation_1_payload = (uint32_t)(str[*i + 1] & UTF8_CONTINUATION_MASK);
        continuation_2_payload = (uint32_t)(str[*i + 2] & UTF8_CONTINUATION_MASK);
        *out_code_point = (lead_payload << 12) | (continuation_1_payload << 6) | continuation_2_payload;
        (*i) += 3;
        return 3;
    }
    if (is_four_byte_sequence) {
        lead_payload = (uint32_t)(lead_byte & UTF8_4_BYTE_DATA_MASK);
        continuation_1_payload = (uint32_t)(str[*i + 1] & UTF8_CONTINUATION_MASK);
        continuation_2_payload = (uint32_t)(str[*i + 2] & UTF8_CONTINUATION_MASK);
        continuation_3_payload = (uint32_t)(str[*i + 3] & UTF8_CONTINUATION_MASK);
        *out_code_point = (lead_payload << 18) | (continuation_1_payload << 12) | (continuation_2_payload << 6) |
                          continuation_3_payload;
        (*i) += 4;
        return 4;
    }
    ++(*i);
    return 1;
}

static inline uint16_t unicode_to_sjis(uint32_t unicode)
{
    int left = 0;
    int right = UNICODE_TO_SJIS_SIZE - 1;
    while (left <= right) {
        int mid = left + ((right - left) / 2);
        if (UNICODE_TO_SJIS[mid].unicode == unicode)
            return UNICODE_TO_SJIS[mid].sjis;
        if (UNICODE_TO_SJIS[mid].unicode < unicode)
            left = mid + 1;
        else
            right = mid - 1;
    }
    return 0;
}

static inline int encode_unicode_to_sjis_bytes(uint32_t unicode_code_point, uint8_t *output_buffer)
{
    if (unicode_code_point <= UTF8_1_BYTE_MAX) {
        output_buffer[0] = (uint8_t)unicode_code_point;
        return 1;
    }
    uint16_t sjis = unicode_to_sjis(unicode_code_point);
    if (0 == sjis)
        return 0;
    if (sjis > LSB_MASK) {
        output_buffer[0] = (uint8_t)((sjis >> 8) & LSB_MASK);
        output_buffer[1] = (uint8_t)(sjis & LSB_MASK);
        return 2;
    }
    output_buffer[0] = (uint8_t)(sjis & LSB_MASK);
    return 1;
}

static inline void fallback_to_raw_utf8(const char *utf8_str)
{
    requires_utf8_eci = true;
    int index = 0;
    while (NULL_TERMINATOR != utf8_str[index]) {
        if (index >= MAX_QR_INPUT_LEN)
            break;
        processed_data[index] = (uint8_t)utf8_str[index];
        ++index;
    }
    processed_data_len = index;
}

static inline bool prepare_qr_data(const char *utf8_str)
{
    kanji_mode_enabled = true;
    requires_utf8_eci = false;
    int input_idx = 0;
    int output_idx = 0;
    while (NULL_TERMINATOR != utf8_str[input_idx]) {
        if (output_idx + 2 >= MAX_QR_INPUT_LEN) {
            kanji_mode_enabled = false;
            break;
        }
        uint32_t unicode_code_point = 0;
        decode_utf8(utf8_str, &input_idx, &unicode_code_point);
        int bytes_written = encode_unicode_to_sjis_bytes(unicode_code_point, &processed_data[output_idx]);
        if (0 == bytes_written) {
            kanji_mode_enabled = false;
            break;
        }
        output_idx += bytes_written;
    }
    if (!kanji_mode_enabled)
        fallback_to_raw_utf8(utf8_str);
    else
        processed_data_len = output_idx;
    return kanji_mode_enabled;
}

static inline void process_qr_data(void)
{
    initialize_gf_tables();
    prepare_qr_data(qr_data);
    int len = processed_data_len;
    const VersionCapacity *vc = determine_version_and_segment(processed_data, len, error_correction_level);
    if (!vc)
        return;
    int target_version = vc->version;
    int target_codewords = vc->data_codewords;
    global_bit_offset = 0;
    wasm_memset(codeword_buffer, 0, sizeof(codeword_buffer));
    if (requires_utf8_eci) {
        append_bits(ECI_MODE_INDICATOR, MODE_INDICATOR_BITS);
        append_bits(ECI_UTF8_DESIGNATOR, ECI_DESIGNATOR_BITS);
    }
    for (int i = 0; i < num_segments; ++i) {
        QRSegment *seg = &segments[i];
        append_bits(seg->mode, MODE_INDICATOR_BITS);
        append_bits(seg->len, get_cci_bits(seg->mode, target_version));
        if (NUMERIC_MODE_INDICATOR == seg->mode)
            numeric_encode_segment_data(processed_data + seg->start, seg->len);
        else if (ALPHANUMERIC_MODE_INDICATOR == seg->mode)
            alphanumeric_encode_segment_data(processed_data + seg->start, seg->len);
        else if (KANJI_MODE_INDICATOR == seg->mode)
            kanji_encode_segment_data(processed_data + seg->start, seg->len);
        else
            byte_encode_segment_data(processed_data + seg->start, seg->len);
    }
    append_terminator(target_codewords);
    append_padding_bits();
    append_pad_codewords(target_codewords);
    generate_interleaved_codewords(codeword_buffer, vc);
    int quiet_zone_width = module_size * QUIET_ZONE_MULTIPLIER;
    int version_modules = get_version_modules(target_version);
    int qr_dim = (quiet_zone_width * 2) + (version_modules * module_size);
    canvas_width = qr_dim;
    canvas_height = qr_dim;
    Canvas c = canvas_create(pixels, canvas_width, canvas_height);
    canvas_fill_rect(&c, 0, 0, canvas_width, canvas_height, C_WHITE);
    QRContext ctx = {.canvas = &c,
                     .version = target_version,
                     .grid_dim = version_modules,
                     .quiet_zone_width = quiet_zone_width,
                     .ec_level = error_correction_level,
                     .vc = vc,
                     .mask_pattern = 0};
    ctx.mask_pattern = apply_best_mask(&ctx);
    emplace_finder_patterns(&ctx);
    emplace_timing_patterns(&ctx);
    emplace_alignment_patterns(&ctx);
    emplace_format_info(&ctx);
    emplace_version_info(&ctx);
    emplace_codewords(&ctx);
}

WASM_EXPORT("set_error_correction_level")
void set_error_correction_level(int level)
{
    if (level >= 0 && level <= 3)
        error_correction_level = (ErrorCorrectionLevel)level;
}

static inline int calculate_remaining_bits(void)
{
    int max_codewords = 0;
    for (int i = VERSION_CAPACITY_LEN - 1; i >= 0; --i) {
        if (VERSION_CAPACITIES[i].ec_level == error_correction_level) {
            max_codewords = VERSION_CAPACITIES[i].data_codewords;
            break;
        }
    }
    int max_bits = max_codewords * BITS_PER_BYTE;
    return max_bits - calculate_total_bits(processed_data, processed_data_len, MAX_QR_VERSION, false);
}

static inline bool fits_largest_version(const char *utf8_str)
{
    prepare_qr_data(utf8_str);
    return calculate_remaining_bits() >= 0;
}

static inline int count_utf16_units(int utf8_len)
{
    return (4 == utf8_len) ? 2 : 1;
}

static inline bool fits_with_repeated_unit(int input_len, const char *unit, int unit_len, int repetitions)
{
    int total_len = input_len + (unit_len * repetitions);
    if (total_len >= MAX_QR_INPUT_LEN)
        return false;
    for (int i = 0; i < repetitions; ++i)
        for (int j = 0; j < unit_len; ++j)
            length_probe_buffer[input_len + (i * unit_len) + j] = unit[j];
    length_probe_buffer[total_len] = NULL_TERMINATOR;
    return fits_largest_version(length_probe_buffer);
}

static inline int find_max_repetitions(int input_len, const char *unit, int unit_len)
{
    int fitting = 0;
    int exceeding = 1;
    while (fits_with_repeated_unit(input_len, unit, unit_len, exceeding)) {
        fitting = exceeding;
        exceeding *= 2;
    }
    while (exceeding - fitting > 1) {
        int middle = fitting + ((exceeding - fitting) / 2);
        if (fits_with_repeated_unit(input_len, unit, unit_len, middle))
            fitting = middle;
        else
            exceeding = middle;
    }
    return fitting;
}

static inline int index_code_points(const char *utf8_str, int utf8_len)
{
    int count = 0;
    for (int i = 0; i < utf8_len;) {
        code_point_offsets[count++] = i;
        uint32_t ignored_code_point = 0;
        decode_utf8(utf8_str, &i, &ignored_code_point);
    }
    code_point_offsets[count] = utf8_len;
    return count;
}

static inline int count_utf16_units_until(int code_point_count)
{
    int units = 0;
    for (int i = 0; i < code_point_count; ++i)
        units += count_utf16_units(code_point_offsets[i + 1] - code_point_offsets[i]);
    return units;
}

static inline bool prefix_fits(const char *utf8_str, int code_point_count)
{
    int prefix_len = code_point_offsets[code_point_count];
    for (int i = 0; i < prefix_len; ++i)
        length_probe_buffer[i] = utf8_str[i];
    length_probe_buffer[prefix_len] = NULL_TERMINATOR;
    return fits_largest_version(length_probe_buffer);
}

static inline int find_longest_fitting_prefix(const char *utf8_str, int code_point_count)
{
    int fitting = 0;
    int exceeding = code_point_count;
    while (exceeding - fitting > 1) {
        int middle = fitting + ((exceeding - fitting) / 2);
        if (prefix_fits(utf8_str, middle))
            fitting = middle;
        else
            exceeding = middle;
    }
    return fitting;
}

WASM_EXPORT("get_max_input_length")
int get_max_input_length(void)
{
    const char *input = get_data_buffer();
    int input_len = wasm_strlen(input);
    int code_point_count = index_code_points(input, input_len);
    int input_utf16_units = count_utf16_units_until(code_point_count);
    if (!fits_largest_version(input)) {
        int fitting_code_points = find_longest_fitting_prefix(input, code_point_count);
        return count_utf16_units_until(fitting_code_points);
    }
    const char *unit = "0";
    int unit_len = 1;
    if (code_point_count > 0) {
        unit = input + code_point_offsets[code_point_count - 1];
        unit_len = input_len - code_point_offsets[code_point_count - 1];
    }
    for (int i = 0; i < input_len; ++i)
        length_probe_buffer[i] = input[i];
    return input_utf16_units + (find_max_repetitions(input_len, unit, unit_len) * count_utf16_units(unit_len));
}

void render(void)
{
    qr_data = get_data_buffer();
    module_size = MODULE_BASE_SIZE * dpr;
    process_qr_data();
}
