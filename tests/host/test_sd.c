#include "check.h"
#include "fakes.h"
#include "sdcard.h"

static void pattern(uint8_t *b, uint8_t seed)
{
  for (unsigned i = 0; i < SD_BLOCK_SIZE; i++)
    b[i] = (uint8_t)(i * 7u + seed);
}

static void crc7_frames_from_vcd(void)
{
  static const struct
  {
    uint8_t cmd;
    uint32_t arg;
    uint8_t crc;
  } v[] = {
    { 0, 0, 0x95 },  { 8, 0x1AA, 0x87 }, { 55, 0, 0x65 },     { 41, 0x40000000, 0x77 }, { 58, 0, 0xFD },
    { 9, 0, 0xAF },  { 10, 0, 0x1B },    { 24, 0x3FFF, 0xD9 }, { 13, 0, 0x0D },          { 17, 0x3FFF, 0xE3 },
  };
  for (unsigned i = 0; i < sizeof v / sizeof v[0]; i++)
  {
    uint8_t f[6];
    sd_build_cmd(f, v[i].cmd, v[i].arg);
    CHECK_EQ(f[0], 0x40u | v[i].cmd);
    CHECK_EQ(f[5], v[i].crc);
  }
  uint8_t f[6];
  sd_build_cmd(f, 24, 0x3FFF);
  static const uint8_t wire[6] = { 0x58, 0x00, 0x00, 0x3F, 0xFF, 0xD9 };
  CHECK_MEM(f, wire, 6);
  sd_build_cmd(f, 0x7F, 0);
  CHECK_EQ(f[0], 0x7F);
}

static void crc7_matches_reference(void)
{
  uint8_t d[5];
  uint32_t x = 12345;
  for (int n = 0; n < 2000; n++)
  {
    for (int i = 0; i < 5; i++)
    {
      x = x * 1103515245u + 12345u;
      d[i] = (uint8_t)(x >> 16);
    }
    CHECK_EQ(sd_crc7(d, 5), fake_crc7(d, 5));
  }
}

static void crc16_vectors(void)
{
  uint8_t blk[SD_BLOCK_SIZE];
  pattern(blk, 0xA5);
  CHECK_EQ(sd_crc16(blk, SD_BLOCK_SIZE), 0x4973);
  CHECK_EQ(sd_crc16(vcd_csd, 16), 0x8931);
  CHECK_EQ(sd_crc16(vcd_cid, 16), 0x52A2);
  CHECK_EQ(sd_crc16((const uint8_t *)"123456789", 9), 0x31C3);
  CHECK_EQ(sd_crc16(blk, 0), 0);
  pattern(blk, 3);
  CHECK_EQ(sd_crc16(blk, SD_BLOCK_SIZE), fake_crc16(blk, SD_BLOCK_SIZE));
}

static void csd_capacity(void)
{
  CHECK_EQ(sd_csd_blocks(vcd_csd), 16384);
  uint8_t v1[16] = { 0 };
  v1[5] = 0x09;
  v1[8] = 0xC0;
  CHECK_EQ(sd_csd_blocks(v1), 16);
  uint8_t v1_2g[16] = { 0 };
  v1_2g[5] = 0x0A;
  v1_2g[6] = 0x03;
  v1_2g[7] = 0xFF;
  v1_2g[8] = 0xC0;
  v1_2g[9] = 0x03;
  v1_2g[10] = 0x80;
  CHECK_EQ(sd_csd_blocks(v1_2g), 4194304);
  uint8_t tiny[16] = { 0 };
  CHECK_EQ(sd_csd_blocks(tiny), 0);
  uint8_t v3[16] = { 0 };
  v3[0] = 0x80;
  CHECK_EQ(sd_csd_blocks(v3), 0);
}

static void cid_parse(void)
{
  sd_cid_t c;
  sd_parse_cid(vcd_cid, &c);
  CHECK_EQ(c.mid, 0x42);
  CHECK_STR(c.oid, "CM");
  CHECK_STR(c.pnm, "WOKWI");
  CHECK_EQ(c.prv, 0x10);
  CHECK_EQ(c.psn, 0xFECAFECAu);
  uint8_t raw[16] = { 0x03, 0x01, 'D', 'S', 'U', 0x80, '1', '6', 0x80, 0, 0, 0, 1 };
  sd_parse_cid(raw, &c);
  CHECK_STR(c.oid, ".D");
  CHECK_STR(c.pnm, "SU.16");
  CHECK_EQ(c.psn, 1);
}

static void names(void)
{
  CHECK_STR(sd_type_str(SD_TYPE_NONE), "none");
  CHECK_STR(sd_type_str(SD_TYPE_V1), "SDv1");
  CHECK_STR(sd_type_str(SD_TYPE_V2_SC), "SDSC");
  CHECK_STR(sd_type_str(SD_TYPE_V2_HC), "SDHC");
  CHECK_STR(sd_stage_str(SD_STAGE_CMD0), "cmd0");
  CHECK_STR(sd_stage_str(SD_STAGE_DONE), "done");
  CHECK_STR(sd_stage_str((sd_stage_t)42), "?");
}

void suite_sd_util(void)
{
  RUN(crc7_frames_from_vcd);
  RUN(crc7_matches_reference);
  RUN(crc16_vectors);
  RUN(csd_capacity);
  RUN(cid_parse);
  RUN(names);
}

typedef struct
{
  fake_sd_t card;
  fake_time_t time;
  sdcard_t sd;
} rig_t;

static rig_t rig;

static void rig_setup(fake_sd_kind_t kind)
{
  fake_sd_init(&rig.card, kind);
  fake_time_init(&rig.time);
  CHECK_EQ(sd_attach(&rig.sd, &rig.card.port, &rig.time.port), HW_OK);
}

static int cmds_equal(const uint8_t *expected, unsigned n)
{
  if (rig.card.ncmd != n)
    return 0;
  return memcmp(rig.card.cmd_log, expected, n) == 0;
}

static void init_sdhc_sequence(void)
{
  rig_setup(FAKE_SD_HC);
  CHECK_EQ(sd_init(&rig.sd), HW_OK);
  static const uint8_t seq[] = { 0, 8, 55, 41, 58, 9, 10 };
  CHECK(cmds_equal(seq, sizeof seq));
  CHECK_EQ(rig.card.arg_log[1], SD_CMD8_ARG);
  CHECK_EQ(rig.card.arg_log[3], SD_ACMD41_HCS);
  CHECK(rig.card.clocks_before_first_cmd >= 74u);
  CHECK_EQ(rig.card.crc7_fail, 0);
  CHECK_EQ(rig.card.nclk, 2);
  CHECK_EQ(rig.card.clk_log[0], SD_INIT_CLOCK_HZ);
  CHECK_EQ(rig.card.clk_log[1], SD_FAST_CLOCK_HZ);
  CHECK_EQ(rig.sd.clock_hz, SD_FAST_CLOCK_HZ);
  CHECK_EQ(rig.sd.type, SD_TYPE_V2_HC);
  CHECK_EQ(rig.sd.stage, SD_STAGE_DONE);
  CHECK_EQ(rig.sd.ocr, 0xC0FF8000u);
  static const uint8_t r7[4] = { 0x00, 0x00, 0x01, 0xAA };
  CHECK_MEM(rig.sd.r7, r7, 4);
  CHECK(rig.sd.has_csd && rig.sd.has_cid);
  CHECK_MEM(rig.sd.csd, vcd_csd, 16);
  CHECK_MEM(rig.sd.cid, vcd_cid, 16);
  CHECK_EQ(rig.sd.blocks, 16384);
  CHECK_EQ(rig.sd.crc_errors, 0);
  CHECK_EQ(rig.time.delays, 0);
}

static void init_acmd41_polling(void)
{
  rig_setup(FAKE_SD_HC);
  rig.card.acmd41_busy = 2;
  CHECK_EQ(sd_init(&rig.sd), HW_OK);
  static const uint8_t seq[] = { 0, 8, 55, 41, 55, 41, 55, 41, 58, 9, 10 };
  CHECK(cmds_equal(seq, sizeof seq));
  CHECK_EQ(rig.time.delays, 2);
}

static void init_sdsc_and_v1(void)
{
  rig_setup(FAKE_SD_SC);
  CHECK_EQ(sd_init(&rig.sd), HW_OK);
  CHECK_EQ(rig.sd.type, SD_TYPE_V2_SC);
  static const uint8_t sc[] = { 0, 8, 55, 41, 58, 16, 9, 10 };
  CHECK(cmds_equal(sc, sizeof sc));
  CHECK_EQ(rig.card.arg_log[5], SD_BLOCK_SIZE);

  rig_setup(FAKE_SD_V1);
  CHECK_EQ(sd_init(&rig.sd), HW_OK);
  CHECK_EQ(rig.sd.type, SD_TYPE_V1);
  static const uint8_t v1[] = { 0, 8, 55, 41, 16, 9, 10 };
  CHECK(cmds_equal(v1, sizeof v1));
  CHECK_EQ(rig.card.arg_log[3], 0);
  CHECK_EQ(rig.sd.ocr, 0);
}

static void init_no_card(void)
{
  rig_setup(FAKE_SD_HC);
  rig.card.present = false;
  CHECK_EQ(sd_init(&rig.sd), HW_TIMEOUT);
  CHECK_EQ(rig.sd.stage, SD_STAGE_CMD0);
  CHECK_EQ(rig.card.ncmd, SD_CMD0_RETRIES);
  CHECK_EQ(rig.sd.type, SD_TYPE_NONE);

  rig_setup(FAKE_SD_HC);
  rig.card.xfer_status = HW_ERROR;
  CHECK_EQ(sd_init(&rig.sd), HW_TIMEOUT);
  CHECK_EQ(rig.card.ncmd, 0);
}

static void init_protocol_errors(void)
{
  rig_setup(FAKE_SD_HC);
  rig.card.r1_override_cmd = 0;
  rig.card.r1_override = 0x00;
  CHECK_EQ(sd_init(&rig.sd), HW_ERROR);
  CHECK_EQ(rig.sd.stage, SD_STAGE_CMD0);
  CHECK_EQ(rig.card.ncmd, SD_CMD0_RETRIES);

  rig_setup(FAKE_SD_HC);
  rig.card.bad_r7 = true;
  CHECK_EQ(sd_init(&rig.sd), HW_EID);
  CHECK_EQ(rig.sd.stage, SD_STAGE_CMD8);

  rig_setup(FAKE_SD_HC);
  rig.card.r1_override_cmd = 8;
  rig.card.r1_override = 0x09;
  CHECK_EQ(sd_init(&rig.sd), HW_ERROR);
  CHECK_EQ(rig.sd.stage, SD_STAGE_CMD8);

  rig_setup(FAKE_SD_HC);
  rig.card.acmd41_never_ready = true;
  CHECK_EQ(sd_init(&rig.sd), HW_TIMEOUT);
  CHECK_EQ(rig.sd.stage, SD_STAGE_ACMD41);
  CHECK(rig.time.now >= SD_ACMD41_TIMEOUT_MS);

  rig_setup(FAKE_SD_HC);
  rig.card.r1_override_cmd = 41;
  rig.card.r1_override = 0x04;
  CHECK_EQ(sd_init(&rig.sd), HW_ERROR);
  CHECK_EQ(rig.sd.stage, SD_STAGE_ACMD41);

  rig_setup(FAKE_SD_HC);
  rig.card.r1_override_cmd = 55;
  rig.card.r1_override = 0x05;
  CHECK_EQ(sd_init(&rig.sd), HW_ERROR);
  CHECK_EQ(rig.sd.stage, SD_STAGE_ACMD41);
  CHECK_EQ(rig.card.cmd_log[rig.card.ncmd - 1], 55);

  rig_setup(FAKE_SD_HC);
  rig.card.r1_override_cmd = 58;
  rig.card.r1_override = 0x04;
  CHECK_EQ(sd_init(&rig.sd), HW_ERROR);
  CHECK_EQ(rig.sd.stage, SD_STAGE_CMD58);

  rig_setup(FAKE_SD_SC);
  rig.card.r1_override_cmd = 16;
  rig.card.r1_override = 0x40;
  CHECK_EQ(sd_init(&rig.sd), HW_ERROR);
  CHECK_EQ(rig.sd.stage, SD_STAGE_CMD16);

  CHECK_EQ(sd_init(NULL), HW_EINVAL);
  CHECK_EQ(sd_attach(NULL, &rig.card.port, &rig.time.port), HW_EINVAL);
  CHECK_EQ(sd_attach(&rig.sd, NULL, &rig.time.port), HW_EINVAL);
  CHECK_EQ(sd_attach(&rig.sd, &rig.card.port, NULL), HW_EINVAL);
}

static void init_register_read_failures(void)
{
  rig_setup(FAKE_SD_HC);
  rig.card.no_token_cmd = 9;
  CHECK_EQ(sd_init(&rig.sd), HW_OK);
  CHECK(!rig.sd.has_csd);
  CHECK_EQ(rig.sd.blocks, 0);
  CHECK(rig.sd.has_cid);

  rig_setup(FAKE_SD_HC);
  rig.card.r1_override_cmd = 10;
  rig.card.r1_override = 0x04;
  CHECK_EQ(sd_init(&rig.sd), HW_OK);
  CHECK(rig.sd.has_csd);
  CHECK(!rig.sd.has_cid);

  rig_setup(FAKE_SD_HC);
  rig.card.r1_override_cmd = 9;
  rig.card.r1_override = 0xFF;
  CHECK_EQ(sd_init(&rig.sd), HW_OK);
  CHECK(!rig.sd.has_csd);

  rig_setup(FAKE_SD_HC);
  rig.card.corrupt_crc = true;
  CHECK_EQ(sd_init(&rig.sd), HW_OK);
  CHECK_EQ(rig.sd.crc_errors, 2);
}

static void read_block(void)
{
  uint8_t buf[SD_BLOCK_SIZE];
  rig_setup(FAKE_SD_HC);
  CHECK_EQ(sd_read_block(&rig.sd, 0, buf), HW_ERROR);
  CHECK_EQ(sd_read_block(&rig.sd, 0, NULL), HW_EINVAL);
  CHECK_EQ(sd_read_block(NULL, 0, buf), HW_EINVAL);
  CHECK_EQ(sd_init(&rig.sd), HW_OK);

  CHECK_EQ(sd_read_block(&rig.sd, 7, buf), HW_OK);
  CHECK_EQ(rig.card.cmd_log[rig.card.ncmd - 1], 17);
  CHECK_EQ(rig.card.arg_log[rig.card.ncmd - 1], 7);
  for (unsigned i = 0; i < SD_BLOCK_SIZE; i++)
    CHECK_EQ(buf[i], (uint8_t)(i ^ 7u));
  CHECK_EQ(rig.sd.crc_errors, 0);

  rig.card.corrupt_crc = true;
  CHECK_EQ(sd_read_block(&rig.sd, 7, buf), HW_OK);
  CHECK_EQ(rig.sd.crc_errors, 1);
  rig.card.corrupt_crc = false;

  rig.card.no_token_cmd = 17;
  CHECK_EQ(sd_read_block(&rig.sd, 7, buf), HW_TIMEOUT);
  rig.card.no_token_cmd = FAKE_SD_NO_CMD;

  rig.card.bad_token = 0x0D;
  CHECK_EQ(sd_read_block(&rig.sd, 7, buf), HW_ERROR);
  rig.card.bad_token = 0;

  rig.card.r1_override_cmd = 17;
  rig.card.r1_override = 0x20;
  CHECK_EQ(sd_read_block(&rig.sd, 7, buf), HW_ERROR);
  rig.card.r1_override_cmd = FAKE_SD_NO_CMD;

  rig.card.xfer_status = HW_ERROR;
  CHECK_EQ(sd_read_block(&rig.sd, 7, buf), HW_TIMEOUT);
  rig.card.xfer_status = HW_OK;

  rig.card.xfer_fail_min_len = SD_BLOCK_SIZE;
  CHECK_EQ(sd_read_block(&rig.sd, 7, buf), HW_ERROR);
  rig.card.xfer_fail_min_len = 0;

  uint32_t n0 = rig.card.ncmd;
  rig.card.miso_low = true;
  CHECK_EQ(sd_read_block(&rig.sd, 7, buf), HW_TIMEOUT);
  CHECK_EQ(rig.card.ncmd, n0);
  rig.card.miso_low = false;
  CHECK_EQ(sd_read_block(&rig.sd, 7, buf), HW_OK);
}

static void read_block_byte_addressing(void)
{
  uint8_t buf[SD_BLOCK_SIZE];
  rig_setup(FAKE_SD_V1);
  CHECK_EQ(sd_init(&rig.sd), HW_OK);
  CHECK_EQ(sd_read_block(&rig.sd, 2, buf), HW_OK);
  CHECK_EQ(rig.card.arg_log[rig.card.ncmd - 1], 1024);
  CHECK_EQ(buf[5], (uint8_t)(5u ^ 2u));
}

static void write_block(void)
{
  uint8_t out[SD_BLOCK_SIZE];
  uint8_t in[SD_BLOCK_SIZE];
  pattern(out, 0xA5);
  rig_setup(FAKE_SD_HC);
  CHECK_EQ(sd_write_block(&rig.sd, 1, out), HW_ERROR);
  CHECK_EQ(sd_write_block(&rig.sd, 1, NULL), HW_EINVAL);
  CHECK_EQ(sd_init(&rig.sd), HW_OK);

  uint32_t n0 = rig.card.ncmd;
  CHECK_EQ(sd_write_block(&rig.sd, 16383, out), HW_OK);
  CHECK_EQ(rig.card.ncmd - n0, 2);
  CHECK_EQ(rig.card.cmd_log[n0], 24);
  CHECK_EQ(rig.card.arg_log[n0], 16383);
  CHECK_EQ(rig.card.cmd_log[n0 + 1], 13);
  CHECK_EQ(rig.card.crc16_fail, 0);
  const uint8_t *stored = fake_sd_block(&rig.card, 16383);
  CHECK(stored != NULL);
  CHECK_MEM(stored, out, SD_BLOCK_SIZE);
  CHECK_EQ(sd_read_block(&rig.sd, 16383, in), HW_OK);
  CHECK_MEM(in, out, SD_BLOCK_SIZE);

  rig.card.busy_bytes = 0;
  CHECK_EQ(sd_write_block(&rig.sd, 1, out), HW_OK);

  rig.card.data_resp = 0x0D;
  CHECK_EQ(sd_write_block(&rig.sd, 2, out), HW_ERROR);
  CHECK(fake_sd_block(&rig.card, 2) == NULL);
  rig.card.data_resp = 0x05;

  rig.card.busy_forever = true;
  CHECK_EQ(sd_write_block(&rig.sd, 3, out), HW_TIMEOUT);
  rig.card.busy_forever = false;

  rig.card.r1_override_cmd = 24;
  rig.card.r1_override = 0x20;
  CHECK_EQ(sd_write_block(&rig.sd, 3, out), HW_ERROR);
  rig.card.r1_override_cmd = 13;
  rig.card.r1_override = 0x04;
  CHECK_EQ(sd_write_block(&rig.sd, 3, out), HW_ERROR);
  rig.card.r1_override_cmd = FAKE_SD_NO_CMD;

  rig.card.xfer_status = HW_ERROR;
  CHECK_EQ(sd_write_block(&rig.sd, 3, out), HW_TIMEOUT);
  rig.card.xfer_status = HW_OK;
  CHECK_EQ(rig.card.crc7_fail, 0);
}

static void write_block_sdsc(void)
{
  uint8_t out[SD_BLOCK_SIZE];
  pattern(out, 1);
  rig_setup(FAKE_SD_SC);
  CHECK_EQ(sd_init(&rig.sd), HW_OK);
  CHECK_EQ(sd_write_block(&rig.sd, 5, out), HW_OK);
  CHECK_EQ(rig.card.arg_log[rig.card.ncmd - 2], 5u * SD_BLOCK_SIZE);
  CHECK(fake_sd_block(&rig.card, 5) != NULL);
}

void suite_sd_proto(void)
{
  RUN(init_sdhc_sequence);
  RUN(init_acmd41_polling);
  RUN(init_sdsc_and_v1);
  RUN(init_no_card);
  RUN(init_protocol_errors);
  RUN(init_register_read_failures);
  RUN(read_block);
  RUN(read_block_byte_addressing);
  RUN(write_block);
  RUN(write_block_sdsc);
}
