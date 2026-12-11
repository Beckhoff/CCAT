# Beckhoff CCAT FPGA
The CCAT (Communication Controller for Automation Technology) FPGA is used inside Beckhoff Embedded PCs and Fieldbus Cards.
It is internally connected via a PC interface (usually PCIe) and offers interfaces for different 
Industrial Fieldbusses (e.g. EtherCAT®)
Because the device is not yet supported by the linux kernel and therefore not recognized as a standard 
Ethernet interface you need this driver to run an EtherCAT® master over this interface.
For further information about EtherCAT® please see links below:

https://www.ethercat.org/ <br>
https://infosys.beckhoff.com/english.php?content=../content/1033/ethercatsystem/index.html

### Supported CCAT functions

- Ethernet (EtherCAT® Master)
- GPIO
- SRAM
- FPGA update

### Supported devices

- [CX50xx](https://www.beckhoff.com/CX5000/)
- [CX51xx](https://www.beckhoff.com/CX5100/)
- [CX20xx](https://www.beckhoff.com/CX2000/)

### How to build and install the kernel modules:

1. cd into ccat <src_dir>
2. make && make install

### How to configure the driver:
All functions are implemented in a single kernel module. <br>
To disable some of the functions modify 'static const struct ccat_driver *const drivers[]' in 'module.c' according to your needs.

### Forwarding of non-EtherCAT frames
After power-on, EtherCAT terminals destroy all frames that aren't EtherCAT
frames and set the locally administered bit in the source MAC of every frame
(forwarding rule 1). See "ESC DL control (0x0100:0x0103)" in the
[EtherCAT slave controller hardware data sheet, section II](https://download.beckhoff.com/download/document/io/ethercat-development-products/ethercat_esc_datasheet_sec2_registers_v3.3.pdf).

On every link up, ccat_netdev writes forwarding rule 0 to the DL control
register (0x0100) of all terminals, so they forward other Ethernet traffic and
leave the source MAC of every frame unchanged. The write also sets the loop
control of all their ports to auto.

Some EtherCAT masters rely on the locally administered bit to tell replies
from their own frames. For them, load ccat_netdev with
`terminals_forward_ethernet=0`, e.g. in `/etc/modprobe.d/ccat.conf`:

    options ccat_netdev terminals_forward_ethernet=0

or set it at runtime, before the link comes up:

    echo 0 | sudo tee /sys/module/ccat_netdev/parameters/terminals_forward_ethernet

The terminals keep forwarding rule 0 until they are powered off, so terminals
that already got the write need a power cycle.
