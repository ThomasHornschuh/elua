# Ethernet receive buffers in eLua

The [Ethernet layer](../src/elua_eth.c) owns the receive storage. A foreground
consumer borrows a read-only view of one frame with `elua_eth_rx_acquire()`
and returns it with `elua_eth_rx_release()`. On Arty these operations correspond
to peeking at the oldest frame in a FIFO and then removing it. Neither operation
copies the payload out of the ring.

## Using the interface

The [public header](../inc/elua_eth.h) defines the frame descriptor.

| Field | Meaning |
| --- | --- |
| `data` | Read-only pointer to the first byte of the Ethernet frame. |
| `len` | Number of valid bytes starting at `data`. |
| `handle` | Opaque slot reference. Leave it unchanged for release. |

```c
elua_eth_frame frame;

if (elua_eth_rx_acquire(&frame))
{
  process_packet(frame.data, frame.len);
  elua_eth_rx_release(&frame);
}
```

A return value of 1 means the caller holds a frame. Release it exactly once,
including on error paths. A return value of 0 means no frame was acquired.
In that case the output descriptor is unchanged and the call creates no
obligation to release anything.

The example assumes that `process_packet()` finishes reading the data before
returning. If processing continues asynchronously, copy the required bytes
before release. Any saved pointer into the buffer becomes invalid for the
caller as soon as the frame is released.

## How the Arty ring protects a borrowed frame

The [Bonfire configuration](../src/platform/bonfire/conf.lua) selects eight
slots and a budget of two reads per interrupt. The hardware interrupt handler
in [platform_int.c](../src/platform/bonfire/platform_int.c) acknowledges the
interrupt and dispatches `INT_ETHERNET_RECV`. The Ethernet layer registers
`rx_irq()` for this event during `elua_eth_init()`.

Only the interrupt handler advances `head`, the next write position. Only
the foreground consumer advances `tail`, the oldest unread position.
Both indices wrap modulo the number of slots. Equal indices mean empty.

Suppose the interrupt handler has received A, B and C. A dot denotes a
slot with no queued frame.

```text
                         slot
                         0 1 2 3 4 5 6 7    tail   head
A, B and C received      A B C . . . . .      0      3
Consumer acquires A      A B C . . . . .      0      3
IRQ receives D and E     A B C D E . . .      0      5
Consumer releases A      . B C D E . . .      1      5
Consumer acquires B      . B C D E . . .      1      5
```

Acquiring A leaves `tail` at 0. The interrupt can continue receiving frames
while the consumer reads A. Releasing A advances `tail` to 1, making slot 0
available for reuse. Release clears the caller's descriptor without erasing
the payload bytes in the slot.

### What happens when the ring fills up?

If A is still held when F and G arrive, `head` reaches 7 and `tail` remains
0. The handler can still drain the next hardware frame into slot 7. Advancing
`head` would make it equal to `tail`, so the handler discards that incoming
frame, increments `drops` and leaves both indices unchanged. A through G
remain intact. This reserved write position gives an eight-slot ring a
capacity of seven queued frames, including the borrowed frame.

The handler also discards frames outside the 14–1518 byte range. A zero
length from the driver indicates that no frame is available and ends the
current interrupt's receive loop.

### Concurrency and defensive checks

The handler writes the payload and length before publishing a new `head`.
The consumer checks `head` before reading the slot and finishes reading
before advancing `tail`. The compiler barriers in the implementation
preserve this ordering on the single-core Arty. This design assumes one
interrupt producer and one foreground consumer. It provides no general
synchronization for multiple threads or CPU cores.

The foreground variable `acquired` tracks the outstanding slot. The IRQ
relies only on the ring indices.

- A second acquire returns 0 until the current frame is released.
- Release returns immediately if no frame is held or the handle points to
  another slot. An immediate double release therefore cannot skip a frame.
- The handle identifies a slot by address. A stale copy of a descriptor
  could match a later acquisition of the same slot. Always release through
  the original descriptor and discard any copies.

## How lwIP uses the frame

In [receive_frames()](../src/elua_lwip_netif.c), the adapter acquires a
frame and allocates a pbuf chain from `PBUF_POOL`. If allocation fails,
it releases the frame and moves on. Otherwise, `pbuf_take()` copies the
payload into the chain. The adapter releases the frame immediately after
the copy attempt, before calling `eth.input()`.

The Arty receive path therefore copies the payload twice.

1. The [EtherLite driver](../src/platform/bonfire/xil_etherlite.c) copies
   from the hardware ping/pong buffer into the ring during the IRQ.
2. The foreground adapter copies from the ring directly into the pbuf chain.

The adapter frees the chain on copy or input failure. On successful input,
lwIP owns the chain and can retain it independently of the Ethernet ring.
See [lwIP integration](LWIP_INTEGRATION.md) for the rest of the packet path.

## TAP and future zero-copy support

On the simulator, acquire polls the [TAP driver](../src/platform/sim/tap.c)
into a single static slot. Release allows the next acquire to refill that
slot. The same lifetime rules apply without an interrupt or ring indices.

The current implementation supports one outstanding frame. Letting lwIP
retain Ethernet storage through `pbuf_custom` would require several frames
to remain outstanding and to be released in arbitrary order. A pool of
individually reusable slots with a separate FIFO of received frames could
support this. A DMA driver would also need a way to lend and reclaim its
hardware buffers through the platform interface.
