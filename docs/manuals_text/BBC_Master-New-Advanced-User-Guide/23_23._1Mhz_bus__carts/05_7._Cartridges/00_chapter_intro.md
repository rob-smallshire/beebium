# 7. Cartridges

The timing requirements are:
 Description                      Symb.     Min.        Max.
 Address (and Read/Write)
 Set-up time                      t as      300ns       1000ns
 Hold time                        t ah      30ns        -
 NPGFC & NPGFD
 Set-up time                      t pgs     250ns       1000ns
 Hold time                        t pgh     30ns        -
 Data (Read/Write)
 Write data set-up time           t dsw     -           150ns
 Write data hold time             t dhw     50ns        -
 Read data set-up time            t dsr     200ns       -
 Read data hold time              t dhr     30ns        -

23.7 Master, Compact & Electron Cartridge Interface
This interface was originally implemented on the Electron Plus 1
expansion unit. It allowed the Electron to accept modules containing
paged ROMs (there is no facility on the main Electron PCB for plugging
in such ROMs). Two similar ROM cartridge slots are provided on the
Master 128. Typically these will be used with extra RAM or ROM plug-
in modules. Additionally it is possible to plug fairly sophisticated pieces
of peripheral hardware into these slots. The Master Compact cartridge
interface has a similar set of signals, but the connector is slightly
different and is not directly compatible with Electron or Master 128
cartridges.

Select 1MHz bus/cartridge OSBYTE
Call address &FFF4
Indirected through &20A
A=&6B (107)

Entry parameters:
    X=0 selects the external bus running at 1MHz
    X=1 selects the internal bus running at 2MHz
    Y=0

On exit:
    X is preserved
    Y is corrupted

                                    413
