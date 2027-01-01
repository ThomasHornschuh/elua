// Frame lifetime and RX ring operation: ../new_doc/ETHERNET_RX.md
#include "platform_conf.h"

#if BUILD_ELUA_ETH
#include "elua_eth.h"
#include "platform.h"

typedef struct
{
  uint32_t data[ELUA_ETH_FRAME_WORDS];
  uint32_t len;
} rx_slot;

static rx_slot *acquired;

static int valid_length(uint32_t len)
{
  return len >= 14 && len <= ELUA_ETH_MAX_FRAME;
}

#if ELUA_ETH_RX_SLOTS
#if ELUA_ETH_RX_SLOTS < 2 || ELUA_ETH_IRQ_BUDGET < 1
#error "Buffered Ethernet needs at least two slots and a positive IRQ budget"
#endif

// Single core. Only the interrupt writes head, only the consumer writes
// tail. The unused slot at head is safe to write even when full.
static rx_slot ring[ELUA_ETH_RX_SLOTS];
static volatile unsigned head, tail;
static volatile unsigned drops;

static void rx_irq(elua_int_resnum unused)
{
  for (unsigned i = 0; i < ELUA_ETH_IRQ_BUDGET; ++i)
  {
    rx_slot *slot = &ring[head];
    uint32_t len = platform_eth_get_packet_nb(slot->data, sizeof slot->data);
    if (!len)
    {
      break;
    }

    unsigned next = (head + 1) % ELUA_ETH_RX_SLOTS;
    if (next == tail || !valid_length(len))
    {
      ++drops;
      continue;
    }

    slot->len = len;
    __asm__ volatile("" ::: "memory");
    head = next;
  }
}

static rx_slot *next_frame(void)
{
  if (tail == head)
  {
    return NULL;
  }

  __asm__ volatile("" ::: "memory");
  // Leave tail in place so the IRQ cannot reuse this slot until release.
  return &ring[tail];
}

#else

static rx_slot *next_frame(void)
{
  static rx_slot slot;
  slot.len = platform_eth_get_packet_nb(slot.data, sizeof slot.data);
  return valid_length(slot.len) ? &slot : NULL;
}

#endif

const uint8_t *elua_eth_init(void)
{
  const uint8_t *mac = platform_eth_init();
#if ELUA_ETH_RX_SLOTS
  if (mac)
  {
    elua_int_set_c_handler(INT_ETHERNET_RECV, rx_irq);
    platform_cpu_set_interrupt(INT_ETHERNET_RECV, 0, PLATFORM_CPU_ENABLE);
  }
#endif
  return mac;
}

void elua_eth_send_packet(const void *data, uint32_t len)
{
  platform_eth_send_packet(data, len);
}

int elua_eth_rx_acquire(elua_eth_frame *frame)
{
  // Reject a second acquire while the consumer still holds a frame.
  if (acquired)
  {
    return 0;
  }

  acquired = next_frame();
  if (!acquired)
  {
    return 0;
  }

  frame->data = (const uint8_t *)acquired->data;
  frame->len = acquired->len;
  frame->handle = acquired;
  return 1;
}

void elua_eth_rx_release(elua_eth_frame *frame)
{
  // Ignore a duplicate release or a handle that points to a different slot.
  if (!acquired || frame->handle != acquired)
  {
    return;
  }

#if ELUA_ETH_RX_SLOTS
  // Finish all reads before allowing the producer to reuse this slot.
  __asm__ volatile("" ::: "memory");
  tail = (tail + 1) % ELUA_ETH_RX_SLOTS;
#endif
  acquired = NULL;
  *frame = (elua_eth_frame){0};
}

#endif
