/**
  ******************************************************************************
  * @file    pn532.c
  * @brief   PN532 driver over HSU (UART) - ISO14443A / MIFARE Classic.
  *
  *  Frame format, host -> PN532:
  *      00 00 FF LEN LCS D4 PD0..PDn DCS 00
  *      LEN = n + 1 (TFI + PD)      LCS = 0x100 - LEN
  *      DCS = 0x100 - (D4 + PD0 + ... + PDn)
  *  Frame format, PN532 -> host:
  *      00 00 FF LEN LCS D5 PD0..PDn DCS 00
  *  Acknowledge frame (sent before every response):
  *      00 00 FF 00 FF 00
  ******************************************************************************
  */

/* Includes ------------------------------------------------------------------*/
#include "pn532.h"
#include <string.h>

#if PN532_USE_I2C
#include "i2c_soft.h"
#endif

#if PN532_I2C_DEBUG
#include "dbg.h"
#define PN532_DBG(...)      Dbg_Printf(__VA_ARGS__)
#define PN532_DBG_HEX(d, n) Dbg_Hex((d), (n))
#else
#define PN532_DBG(...)      ((void)0)
#define PN532_DBG_HEX(d, n) ((void)0)
#endif

/* Private define ------------------------------------------------------------*/
#define PN532_FRAME_MAX        64u

#define PN532_PREAMBLE         0x00u
#define PN532_STARTCODE1       0x00u
#define PN532_STARTCODE2       0xFFu
#define PN532_POSTAMBLE        0x00u
#define PN532_TFI_HOST2PN532   0xD4u
#define PN532_TFI_PN5322HOST   0xD5u

#define PN532_BYTE_TIMEOUT_MS  10u    /* max wait for a single byte        */
#define PN532_TX_TIMEOUT_MS    100u   /* max time to push a frame out      */

/* Private variables ---------------------------------------------------------*/
#if !PN532_USE_I2C
static UART_HandleTypeDef *s_uart = NULL;
#endif

/* Optional RX trace hook, NULL = disabled. */
void (*PN532_TraceRx)(uint8_t byte) = NULL;

/* Private functions ---------------------------------------------------------*/

/**
  * @brief  Milliseconds elapsed since t0 (wrap-around safe).
  */
static uint32_t pn532_elapsed(uint32_t t0)
{
    return (uint32_t)(HAL_GetTick() - t0);
}

#if PN532_USE_I2C
/* ---- I2C transport ------------------------------------------------------ */
/* An I2C read returns one status byte (0x01 = a frame is ready) followed by
   the usual 00 00 FF ... frame.  Bytes are buffered so that the frame
   parser above can stay completely unchanged.                            */
static uint8_t s_rxbuf[PN532_FRAME_MAX + 8u];
static uint8_t s_rxlen = 0u;
static uint8_t s_rxpos = 0u;

static uint8_t pn532_i2c_poll(uint32_t timeout_ms)
{
    uint8_t  raw[40];                   /* long reads are fragile at low speed */
    uint8_t  status;
    uint8_t  len;
    uint16_t n;
    uint16_t i;
    uint32_t t0 = HAL_GetTick();

    for (;;)
    {
        if ((I2C_Read(PN532_I2C_ADDR, &status, 1u) == 0u) && (status == 0x01u))
        {
            if (I2C_Read(PN532_I2C_ADDR, raw, (uint16_t)sizeof(raw)) == 0u)
            {
                PN532_DBG("[I2C] ready, raw: ");
                PN532_DBG_HEX(raw, 16u);
                PN532_DBG("\r\n");

                for (i = 0u; (uint16_t)(i + 7u) < (uint16_t)sizeof(raw); i++)
                {
                    if ((raw[i] == 0x00u) && (raw[i + 1u] == 0x00u) && (raw[i + 2u] == 0xFFu))
                    {
                        len = raw[i + 3u];
                        if (len == 0u)
                        {
                            /* leftover ACK frame from the previous command:
                               ignore it and look for the real response.   */
                            i = (uint16_t)(i + 5u);
                            continue;
                        }
                        n = (uint16_t)((uint16_t)len + 7u);
                        if ((uint16_t)(i + n) <= (uint16_t)sizeof(s_rxbuf))
                        {
                            memcpy(s_rxbuf, &raw[i], n);
                            s_rxlen = (uint8_t)n;
                            s_rxpos = 0u;
                            return PN532_OK;
                        }
                    }
                }
            }
        }
        if ((uint32_t)(HAL_GetTick() - t0) >= timeout_ms)
        {
            return PN532_ERR_TIMEOUT;
        }
    }
}

static uint8_t pn532_uart_write(const uint8_t *data, uint16_t len)
{
    uint8_t r = 0xFFu;
    uint8_t tries;

    /* The PN532 NACKs data bytes while it is busy, so retry a few times. */
    for (tries = 0u; tries < 3u; tries++)
    {
        r = I2C_Write(PN532_I2C_ADDR, data, len);
        if (r == 0u)
        {
            break;
        }
        HAL_Delay(2u);
    }

    PN532_DBG("[I2C] tx %u bytes, nack=%u (0=ok, 255=addr)\r\n",
              (unsigned)len, (unsigned)r);

    return (r == 0u) ? PN532_OK : PN532_ERR_TIMEOUT;
}

static uint8_t pn532_uart_read(uint8_t *c, uint32_t timeout_ms)
{
    if (s_rxpos >= s_rxlen)
    {
        if (pn532_i2c_poll(timeout_ms) != PN532_OK)
        {
            return PN532_ERR_TIMEOUT;
        }
    }
    *c = s_rxbuf[s_rxpos++];
    if (PN532_TraceRx != NULL)
    {
        PN532_TraceRx(*c);
    }
    return PN532_OK;
}
#else  /* ---------------- HSU / UART transport ------------------------------ */

/**
  * @brief  Send raw bytes to the module.
  */
static uint8_t pn532_uart_write(const uint8_t *data, uint16_t len)
{
    if (s_uart == NULL)
    {
        return PN532_ERR_PARAM;
    }
    if (HAL_UART_Transmit(s_uart, (uint8_t *)data, len, PN532_TX_TIMEOUT_MS) != HAL_OK)
    {
        return PN532_ERR_TIMEOUT;
    }
    return PN532_OK;
}

/**
  * @brief  Wait for one byte from the module.
  */
static uint8_t pn532_uart_read(uint8_t *c, uint32_t timeout_ms)
{
    if (s_uart == NULL)
    {
        return PN532_ERR_PARAM;
    }
    if (HAL_UART_Receive(s_uart, c, 1u, timeout_ms) != HAL_OK)
    {
        return PN532_ERR_TIMEOUT;
    }
    if (PN532_TraceRx != NULL)
    {
        PN532_TraceRx(*c);
    }
    return PN532_OK;
}
#endif /* PN532_USE_I2C */

/**
  * @brief  Build and transmit a command frame.
  * @param  pd  command + parameters (without TFI)
  */
static uint8_t pn532_send_command(const uint8_t *pd, uint8_t len)
{
    uint8_t buf[PN532_FRAME_MAX];
    uint8_t n = 0u;
    uint8_t sum = 0u;
    uint8_t i;
    uint8_t lenByte = (uint8_t)(len + 1u);   /* TFI + PD */

    if ((uint16_t)len + 8u > PN532_FRAME_MAX)
    {
        return PN532_ERR_PARAM;
    }

    buf[n++] = PN532_PREAMBLE;
    buf[n++] = PN532_STARTCODE1;
    buf[n++] = PN532_STARTCODE2;
    buf[n++] = lenByte;
    buf[n++] = (uint8_t)(~lenByte + 1u);       /* LCS */
    buf[n++] = PN532_TFI_HOST2PN532;
    sum = PN532_TFI_HOST2PN532;

    for (i = 0u; i < len; i++)
    {
        buf[n++] = pd[i];
        sum = (uint8_t)(sum + pd[i]);
    }

    buf[n++] = (uint8_t)(~sum + 1u);           /* DCS */
    buf[n++] = PN532_POSTAMBLE;

    return pn532_uart_write(buf, n);
}

/**
  * @brief  Receive one complete frame.
  * @param  body     out: frame contents (TFI + PD)
  * @param  bodyLen  out: number of bytes in body, 0 for an ACK frame
  */
static uint8_t pn532_read_frame(uint8_t *body, uint8_t *bodyLen, uint32_t timeout_ms)
{
    uint8_t  c;
    uint8_t  zeros = 0u;
    uint8_t  len;
    uint8_t  lcs;
    uint8_t  dcs;
    uint8_t  sum;
    uint8_t  i;
    uint32_t t0 = HAL_GetTick();

    /* 1) synchronise on the 00 00 FF start code ---------------------------- */
    for (;;)
    {
        if (pn532_elapsed(t0) >= timeout_ms)
        {
            return PN532_ERR_TIMEOUT;
        }
        if (pn532_uart_read(&c, PN532_BYTE_TIMEOUT_MS) != PN532_OK)
        {
            continue;
        }
        if (c == PN532_PREAMBLE)
        {
            if (zeros < 2u)
            {
                zeros++;
            }
        }
        else if ((c == PN532_STARTCODE2) && (zeros >= 2u))
        {
            break;
        }
        else
        {
            zeros = 0u;
        }
    }

    /* 2) LEN and LCS ------------------------------------------------------- */
    if (pn532_uart_read(&len, PN532_BYTE_TIMEOUT_MS) != PN532_OK)
    {
        return PN532_ERR_TIMEOUT;
    }
    if (pn532_uart_read(&lcs, PN532_BYTE_TIMEOUT_MS) != PN532_OK)
    {
        return PN532_ERR_TIMEOUT;
    }
    if ((uint8_t)(len + lcs) != 0x00u)
    {
        return PN532_ERR_FRAME;
    }
    if (len > PN532_FRAME_MAX)
    {
        return PN532_ERR_FRAME;
    }

    /* 3) ACK frame: LEN = 0, only the postamble follows --------------------- */
    if (len == 0u)
    {
        (void)pn532_uart_read(&c, PN532_BYTE_TIMEOUT_MS);
        *bodyLen = 0u;
        return PN532_OK;
    }

    /* 4) body (TFI + PD) --------------------------------------------------- */
    sum = 0u;
    for (i = 0u; i < len; i++)
    {
        if (pn532_uart_read(&c, PN532_BYTE_TIMEOUT_MS) != PN532_OK)
        {
            return PN532_ERR_TIMEOUT;
        }
        body[i] = c;
        sum = (uint8_t)(sum + c);
    }

    /* 5) DCS and postamble -------------------------------------------------- */
    if (pn532_uart_read(&dcs, PN532_BYTE_TIMEOUT_MS) != PN532_OK)
    {
        return PN532_ERR_TIMEOUT;
    }
    if ((uint8_t)(sum + dcs) != 0x00u)
    {
        return PN532_ERR_FRAME;
    }
    (void)pn532_uart_read(&c, PN532_BYTE_TIMEOUT_MS);

    *bodyLen = len;
    return PN532_OK;
}

#if !PN532_USE_I2C
/**
  * @brief  Wait for the ACK frame that follows every command (HSU only).
  */
static uint8_t pn532_wait_ack(uint32_t timeout_ms)
{
    uint8_t  body[PN532_FRAME_MAX];
    uint8_t  bodyLen = 0u;
    uint32_t t0 = HAL_GetTick();

    for (;;)
    {
        uint32_t elapsed;

        if (pn532_elapsed(t0) >= timeout_ms)
        {
            return PN532_ERR_ACK;
        }
        elapsed = pn532_elapsed(t0);
        if (pn532_read_frame(body, &bodyLen, timeout_ms - elapsed) == PN532_ERR_TIMEOUT)
        {
            return PN532_ERR_ACK;
        }
        if (bodyLen == 0u)
        {
            return PN532_OK;          /* ACK received */
        }
        return PN532_OK;              /* data frame first: rare, accept it */
    }
}
#endif /* !PN532_USE_I2C */

/**
  * @brief  Send a command and wait for its response.
  * @param  resp      out: whole frame body, resp[0] = 0xD5, resp[1] = cmd + 1
  * @param  respLen   out: body length
  */
static uint8_t pn532_call(const uint8_t *cmd, uint8_t cmdLen,
                          uint8_t *resp, uint8_t *respLen, uint32_t timeout_ms)
{
    uint8_t  body[PN532_FRAME_MAX];
    uint8_t  bodyLen = 0u;
    uint8_t  r;
    uint32_t t0;

    r = pn532_send_command(cmd, cmdLen);
    if (r != PN532_OK)
    {
        return r;
    }

    t0 = HAL_GetTick();
#if !PN532_USE_I2C
    r = pn532_wait_ack(timeout_ms);
    if (r != PN532_OK)
    {
        return r;
    }
#endif

    for (;;)
    {
        uint32_t elapsed = pn532_elapsed(t0);

        if (elapsed >= timeout_ms)
        {
            return PN532_ERR_TIMEOUT;
        }
        r = pn532_read_frame(body, &bodyLen, timeout_ms - elapsed);
        if (r == PN532_ERR_TIMEOUT)
        {
            return PN532_ERR_TIMEOUT;
        }
        if (r != PN532_OK)
        {
            continue;                                   /* drop bad frame    */
        }
        if (bodyLen < 2u)
        {
            continue;                                   /* stray ACK         */
        }
        if (body[0] != PN532_TFI_PN5322HOST)
        {
            continue;
        }
        if (body[1] != (uint8_t)(cmd[0] + 1u))
        {
            continue;                                   /* not our answer    */
        }
        memcpy(resp, body, bodyLen);
        *respLen = bodyLen;
        return PN532_OK;
    }
}

/* Exported functions --------------------------------------------------------*/

uint8_t PN532_Init(UART_HandleTypeDef *huart)
{
#if PN532_USE_I2C
    (void)huart;
    I2C_SoftInit();
    s_rxlen = 0u;
    s_rxpos = 0u;
    return PN532_OK;
#else
    static const uint8_t wakeup[16] = { 0x55u, 0x55u, 0u, 0u, 0u, 0u, 0u, 0u,
                                        0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u };
    uint8_t  c;
    uint8_t  i;
    uint32_t t0;

    if (huart == NULL)
    {
        return PN532_ERR_PARAM;
    }
    s_uart = huart;

    /* throw away bytes left over from a previous run */
    for (i = 0u; i < 32u; i++)
    {
        if (pn532_uart_read(&c, 1u) != PN532_OK)
        {
            break;
        }
    }

    /* HSU wake-up sequence: 0x55 0x55 then 14 zero bytes.
       Some PN532 firmwares stay in a low power state after power-up and
       ignore commands until this pulse has been received.  It is harmless
       when the chip is already awake.                                      */
    (void)pn532_uart_write(wakeup, (uint16_t)sizeof(wakeup));

    /* give the module time to come back */
    t0 = HAL_GetTick();
    while ((uint32_t)(HAL_GetTick() - t0) < 50u)
    {
        /* wait */
    }

    /* drop anything the wake-up may have produced */
    for (i = 0u; i < 32u; i++)
    {
        if (pn532_uart_read(&c, 1u) != PN532_OK)
        {
            break;
        }
    }

    return PN532_OK;
#endif /* PN532_USE_I2C */
}

uint8_t PN532_GetFirmwareVersion(uint32_t *version)
{
    uint8_t cmd[1] = { PN532_CMD_GET_FW_VERSION };
    uint8_t resp[PN532_FRAME_MAX];
    uint8_t respLen = 0u;
    uint8_t r;

    r = pn532_call(cmd, 1u, resp, &respLen, 500u);
    if (r != PN532_OK)
    {
        return r;
    }
    if (respLen < 6u)                       /* D5 03 IC Ver Rev Support      */
    {
        return PN532_ERR_FRAME;
    }
    if (version != NULL)
    {
        *version = ((uint32_t)resp[2] << 24) | ((uint32_t)resp[3] << 16) |
                   ((uint32_t)resp[4] << 8)  |  (uint32_t)resp[5];
    }
    return PN532_OK;
}

uint8_t PN532_SAMConfiguration(void)
{
    uint8_t cmd[4] = { PN532_CMD_SAM_CONFIGURATION, 0x01u, 0x14u, 0x01u };
    uint8_t resp[PN532_FRAME_MAX];
    uint8_t respLen = 0u;
    uint8_t r;

    r = pn532_call(cmd, 4u, resp, &respLen, 500u);
    if (r != PN532_OK)
    {
        return r;
    }
    if (respLen < 2u)
    {
        return PN532_ERR_FRAME;
    }
    return PN532_OK;
}

uint8_t PN532_ListPassiveTarget(PN532_Target *t, uint32_t timeout_ms)
{
    uint8_t cmd[3] = { PN532_CMD_IN_LIST_PASSIVE, 0x01u, 0x00u };
    uint8_t resp[PN532_FRAME_MAX];
    uint8_t respLen = 0u;
    uint8_t off = 8u;
    uint8_t r;

    if (t == NULL)
    {
        return PN532_ERR_PARAM;
    }

    /* D5 4B NbTg Tg SENS_RES(2) SEL_RES NFCIDLen NFCID...                 */
    r = pn532_call(cmd, 3u, resp, &respLen, timeout_ms);
    if (r != PN532_OK)
    {
        return r;
    }
    if (respLen < 3u)
    {
        return PN532_ERR_RESP;
    }
    if (resp[2] == 0x00u)
    {
        return PN532_NO_CARD;               /* no card in the field          */
    }
    if (respLen < 8u)
    {
        return PN532_ERR_RESP;
    }

    memset(t, 0, sizeof(*t));
    t->target     = resp[3];
    t->sensRes[0] = resp[4];
    t->sensRes[1] = resp[5];
    t->selRes     = resp[6];
    t->uidLen     = resp[7];

    /* Some firmwares echo BrTy as well; detect and shift by one byte.      */
    if ((t->uidLen != 4u) && (t->uidLen != 7u) && (t->uidLen != 10u) &&
        ((resp[8] == 4u) || (resp[8] == 7u) || (resp[8] == 10u)))
    {
        t->sensRes[0] = resp[5];
        t->sensRes[1] = resp[6];
        t->selRes     = resp[7];
        t->uidLen     = resp[8];
        off           = 9u;
    }

    if ((t->uidLen == 0u) || (t->uidLen > 10u))
    {
        return PN532_ERR_RESP;
    }
    if (respLen < (uint8_t)(off + t->uidLen))
    {
        return PN532_ERR_FRAME;
    }
    memcpy(t->uid, &resp[off], t->uidLen);

    return PN532_OK;
}

uint8_t PN532_InDataExchange(uint8_t target, const uint8_t *tx, uint8_t txLen,
                             uint8_t *rx, uint8_t *rxLen, uint32_t timeout_ms)
{
    uint8_t cmd[2u + 16u];
    uint8_t resp[PN532_FRAME_MAX];
    uint8_t respLen = 0u;
    uint8_t r;

    if ((tx == NULL) || (txLen > 16u))
    {
        return PN532_ERR_PARAM;
    }

    cmd[0] = PN532_CMD_IN_DATA_EXCHANGE;
    cmd[1] = target;
    memcpy(&cmd[2], tx, txLen);

    r = pn532_call(cmd, (uint8_t)(txLen + 2u), resp, &respLen, timeout_ms);
    if (r != PN532_OK)
    {
        return r;
    }
    if (respLen < 3u)                        /* D5 41 Status ...             */
    {
        return PN532_ERR_FRAME;
    }
    if (resp[2] != 0x00u)                    /* 0x01 = timeout, 0x14 = auth  */
    {
        if (rxLen != NULL)
        {
            *rxLen = 0u;
        }
        return PN532_ERR_STATUS;
    }

    if ((rx != NULL) && (rxLen != NULL))
    {
        uint8_t n = (uint8_t)(respLen - 3u);

        if (n > *rxLen)
        {
            n = *rxLen;
        }
        memcpy(rx, &resp[3], n);
        *rxLen = n;
    }
    return PN532_OK;
}

uint8_t PN532_MifareAuth(uint8_t target, uint8_t block, uint8_t keyType,
                         const uint8_t key[6], const uint8_t *uid, uint8_t uidLen)
{
    uint8_t tx[10u + 10u];
    uint8_t n = 0u;

    if ((key == NULL) || (uid == NULL) || (uidLen > 10u))
    {
        return PN532_ERR_PARAM;
    }

    tx[n++] = (keyType == 0u) ? MIFARE_AUTH_A : MIFARE_AUTH_B;
    tx[n++] = block;
    memcpy(&tx[n], key, 6u);
    n = (uint8_t)(n + 6u);
    memcpy(&tx[n], uid, uidLen);
    n = (uint8_t)(n + uidLen);

    /* The PN532 replies D5 41 00 when the authentication succeeded.        */
    return PN532_InDataExchange(target, tx, n, NULL, NULL, 500u);
}

uint8_t PN532_MifareRead(uint8_t target, uint8_t block, uint8_t out[16])
{
    uint8_t tx[2] = { MIFARE_READ, block };
    uint8_t rx[16];
    uint8_t rxLen = (uint8_t)sizeof(rx);
    uint8_t r;

    r = PN532_InDataExchange(target, tx, 2u, rx, &rxLen, 500u);
    if (r != PN532_OK)
    {
        return r;
    }
    if (rxLen < 16u)
    {
        return PN532_ERR_FRAME;
    }
    memcpy(out, rx, 16u);
    return PN532_OK;
}

uint8_t PN532_ExtractText(const uint8_t *src, uint8_t srcLen,
                          char *out, uint8_t outMax)
{
    uint8_t i = 0u;
    uint8_t runStart = 0u;
    uint8_t runLen = 0u;
    uint8_t bestStart = 0u;
    uint8_t bestLen = 0u;

    if ((src == NULL) || (out == NULL) || (outMax < 2u))
    {
        return 0u;
    }

    /* Keep the longest run of printable ASCII / GB2312 characters, so that
       padding, NDEF headers and other binary fields are skipped.           */
    while (i < srcLen)
    {
        uint8_t used = 0u;

        if ((src[i] >= 0x20u) && (src[i] <= 0x7Eu))
        {
            used = 1u;
        }
        else if ((src[i] >= 0xA1u) && (src[i] <= 0xF7u) &&
                 ((uint8_t)(i + 1u) < srcLen) &&
                 (src[i + 1u] >= 0xA1u) && (src[i + 1u] <= 0xFEu))
        {
            used = 2u;                       /* one GB2312 double byte char   */
        }

        if (used != 0u)
        {
            if (runLen == 0u)
            {
                runStart = i;
            }
            runLen = (uint8_t)(runLen + used);
            i = (uint8_t)(i + used);
        }
        else
        {
            if (runLen > bestLen)
            {
                bestLen = runLen;
                bestStart = runStart;
            }
            runLen = 0u;
            i++;
        }
    }
    if (runLen > bestLen)
    {
        bestLen = runLen;
        bestStart = runStart;
    }

    if (bestLen > (uint8_t)(outMax - 1u))
    {
        bestLen = (uint8_t)(outMax - 1u);
    }
    memcpy(out, &src[bestStart], bestLen);
    out[bestLen] = '\0';

    return bestLen;
}
