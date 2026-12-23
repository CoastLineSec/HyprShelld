# Graphics cards and virtual machines

[User guide](../index.md) · [Bar](../bar.md)

Choose **Configure…** beside [System Monitor](monitor.md) in **Settings → Desktop & panels → Widgets**. You can show a different GPU in each copy.

## Choose a graphics card

**GPU** is enabled by default under **Panel sections**. The panel shows utilization, temperature,
power in watts and dedicated video memory when available. **Show panel graphs**
also controls the GPU history. The bar keeps its existing CPU and memory
layout until you select **GPU only** or **CPU, memory and GPU**.

Use **Graphics device** to save a card for this widget. **Automatic** uses
the first card reported by hyprhwmon. Identical cards are distinguished by
their PCI addresses. The picker in the panel lets you inspect another card
until you close the panel. If a saved card is disconnected, the widget keeps
its address and waits for it to return. Histories stay separate for each GPU.

For Intel GPUs, **Busiest engine class · visible clients** measures work
attributed to applications hyprhwmon can observe under your account. Other
users’ work or short-lived applications may be absent. A GPU can be awake
with no engine activity. A dash means the driver has not supplied enough
data to measure utilization. A measured idle interval reads 0%.

An integrated GPU may use system memory exclusively. In that case there is
no dedicated VRAM row. Some drivers report only the capacity. If Intel
utilization or VRAM is missing, check the [monitoring service](../installation.md).

## See how much CPU a virtual machine uses

Enable **Virtual machines** in the widget’s configuration and open the
panel. This requires a hyprhwmon daemon with the optional `vms` capability.
HyprShelld requests VM details only while that panel is open.

The bar and main graph keep showing the whole computer. The additional
section estimates the host share excluding the listed VMs and shows each
VM’s share of total CPU capacity, including emulator overhead. Where
available, a second percentage measures how busy its virtual CPU threads
are relative to their own capacity. Those threads already count toward
the total.

For example, two vCPUs on a four-CPU machine can be idle. If both spend
half the interval running, they use about 25% of the whole machine before
emulator overhead. The RAM figure is what the host charges to the VM,
including overhead. The guest’s own memory meter may differ.

Hyprhwmon recognizes readable libvirt/QEMU scopes in the cgroup v2
`machine.slice` hierarchy. Other workloads remain in the host estimate.
A dash means the counters are unavailable or still warming up. The host
cannot infer utilization of a fully passed-through GPU from these counters.
