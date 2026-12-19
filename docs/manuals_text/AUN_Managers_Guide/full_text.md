AUN Manager's Guide


CllPHil
CltlPSlil
111 ....
..t
t::U:::




  lnm • I IL"2JI !im i...f
 IHDist4 :I Ins        •t
     Copyright© 1992 Acorn Computers Limited. All rights reserved.
     Publ ished by Acorn Computers Technical Publications Department.

     No part of this publication may be reproduced or transmitted, in any form or by
     any means, electronic, mechanical , photocopying, recording or otherwise, or
     stored in any retrieval system of any nature, without the written permission of the
     copyright holder and the publisher, application for which shall be made to the
     publisher.
     The product described in this manual is not intended for use as a critical
     component in li fe support devices or any system in which failure could be expected
     to result in personal injury.

     The product described in this manual is subject to contin uous development and
     improvement. Al l in formation of a technical nature and particulars of the product
     and its use (including the information and particu lars in this manual) are given by
     Acorn Computers Limited in good faith. However, Acorn Computers Limited
     cannot accept any liability for any loss or damage arising from the use of any
     i nformat ion o r particulars in this manual.

     If you have any comments on this manual, please comp lete the form at the back of
     the manual and send it to the address given t here.

     Acorn supplies its products through an international distribution network. Your
     supplier is available to help resolve any queries you might have.
     Within this p ublication, the term 'BBC' is used as an abbreviation for 'British
     Broadcasting Corporation'.

     The software and associated documentation is based in part on the Fourth
     Berkeley Software Distribution under license from the Regents of the University of
     California. We acknowledge the Regents of t he University of California and the
     Electrical Engineering and Computer Science Department at the Berkeley Campus
     of the University of Cal ifornia and other contributors to that Software Distribution .

     ACORN, the ACORN logo, ARCHIMEDES and ECON ET are trademarks of Acorn
     Computers Limited .

     Ethernet is a trademark of the Xerox Corporation.
     UNIX is a trademark of AT&T.
     All other trademarks are acknowledged.


     Published by Acorn Computers Limited
     ISBN I 85250 127 7
     Part number 0484,02 1
     Issue I , July 1992



ii
     Contents


     Contents iii
..
     About this guide vii
        Conventions used vii
            Typefaces vii
            Command syntax vii
        Finding out more viii
        Reader comments viii

     Introduction to AUN 1
        Using an AUN network 2
        AUN concepts 2
            Networks 2
            Nets 3
            Stations 4
        Software 5
        Machine requirements 5
            Memory usage 6
        Coexistence with existing machines 6
            Econet 6
            Ethernet 7
        Coexistence with TCP/IP 7
            Adding AUN-configured stations to an existing TCP/IP network 7
            Adding NFS file servers to an existing AUN network 7
        The Broadcast Loader 7
            Enabling or disabling the Broadcast Loader 8

     Design and installation of your network 9
        Networking technologies 9
           Relative speeds 9
            Limitations I 0
           Cost 11
           Future developments in networking technologies I 2
        Cabling I 3




                                                                             iii
Contents



              Topology 13
                   Backbone networks 13
                   Positioning gateway st ations 14
              Network st ations 14
                   Using a station both as a gateway and as a server 14
              Infrastructure 15
                   Installi ng new networks 15
                   Upgrading existing Econet networks 15

           Installing the software 21
              ROM based client stations 22
              Econet based client stations 23
                   Ensure the st ation's configuration is correct 23
                   Set up the file server 23
              Disc based stat ions 25
              Using discs 25
                   Nam ing and labell ing discs 26
              Cl ient installation 26
                   Configure the BootNet appl ication 26
              Gateway installation 28
                   Create t he Gat eway application's Map file 28
                   Create the Gateway application's Configure file 30
                   Configure the Gateway application 32
              Setting up Level 4 Fi leServers and Spoolers 35
                   Upgrading old softwa re 35
              Loading t he softwa re 36
                   Set up a desktop boot file 36
                   Ensure the st ation's configuration is correct 37

           Troubleshooting 39
              Wa rni ngs and error messages 39
                  Client stations 39
                  Gateway stations 40
              Problems commun icat ing between different networks 41
              Rein itialising t he AUN modules 41




IV
                                                                          Contents




     Commands 43
        *Commands 44
           *Configure BootNet 44
           *Devicei nfo 45
..         *Inet info 46
           *NetMap 47
           *Net Probe 48
..         *NetStat 49
           * NetTraceOff 50
           * NetTraceOn 5 I
           *Networks 52
           *Set Stati on 53

     Technical information 55
        Protocols 55
        Software 55
            The software i n detail 56
        Addresses in Econet and AUN 57
        AUN IP address configurati on 58
            How a gateway station finds its fu l l IP address 58
            How a cl ient station finds its full IP address 60
            Defau lt addresses 60
        Application program interface 61
            Const raints on t he use of Econet SW! ca lls over AUN 61

     Appendix: AUN and TCP/IP 65
        The Broadcast Loader 65
        Adding AUN-configured stations to an existing TCP/IP network 66
            Cl ient installation 67
            Loading the software 68
        Adding NFS fi le servers to an existing AUN network 68

     Glossary 69
     Index 73




                                                                                v
vi
                  About this guide


                     his guide is written for a network manager running or establishing a network to
.                 T  which RISC OS computers are connected. It tel ls you how to install and
                  maintain the accompanying AUN software.
                  It doesn't tell you how to use the software. This is because the user interface is
                  identical to that used by existing Econet software. which is fully described in the
                  guides supplied with your computer. If you're not already fam iliar with this
                  software you - and your users - should refer to the RISC OS 3 User Guide.
                  It likewise doesn't provide detailed information about installing and maintaining
                  Econet or Ethernet, or any other specific network type. This information is
                  avai lable from other sources via your Acorn Net work Dealer. Finally, it gives little
                  specific guidance about the physical design of a site-wide network. since th is will
                  vary widely depending on the layout and requirements of the site. Again. this is a
                  matter for consultation between you and your Acorn Network Dealer.


    Conventions used
                  Certain conventions are used in this guide:

            Typefaces
                  Courier type is used for the text of example files and commands. Since all
                  characters are the same width in Courier. this makes it easier for you to te ll where
                  there should be spaces.
                  Bold Courier type is used in some examples to show input from the user. We
                  only use it where we need to distinguish between user input and computer output.

            Command syntax
                  Special symbols are used when defining the syntax for commands:
                  •     Italics indicate that you must substitute an actual value. For example.
                        filename means that you must supply an actual filename.
                  •     Braces indicates that the item enclosed is optional. For example. [KJ shows
                        that you may omit the letter 'K'.
                  •     A bar indicates an option. For example. O 11 means that you must supply the
                        valueOor I.



                                                                                                      vii
Finding out more




Finding out more
                   For details of how to set up and maintain your computer. refer to the Welcome Guide
                   supplied with your computer. The Welcome Guide also contains an introduction to
                   the desktop which new users will find particularly helpful.

                   For details on the use of your computer and of its application suite, refer to the
                   guides supplied with it - such as the RISC OS 3 User Guide.


Reader comments
                   If you have any comments on thi s guide. please complete the form at the back of
                   the manual and send it to the address given there .




viii
1   Introduction to AUN


       he AUN software that this guide describes forms the core component of
    T  Acorn's new networking strategy, called Acorn Universal Networking (AUN). AUN
    uses an industry standard method of passing data over a network: a protocol called
    TCP/IP.

    AUN uses the TCP/IP standard in such a way as to retain Econet's existing
    interfaces - both to users and to programs - so your users won't need to learn new
    skills, and your existing network programs should continue to work. AUN will work
    over your existing Econet network. However, it also gives you access to the wide
    range of networking technologies that support TCP/IP. and consequently a choice
    of prices and performance. For example, it gives you access to Ethernet. which
    offers a far higher performance than Econet. and which also - like TCP/IP - offers
    the benefits of being an industry standard.
    Consequently, any migration from Econet to a faster technology such as Ethernet
    can be done on a step-by step basis, as required and as budgets allow, with
    minimum disruption. You can replace parts of your Econet with Ethernet. or add
    new segments of Ethernet; the only apparent change will be in the network's speed.
    Your investment in existing equipment and training will be maintained.

    AUN enables you to transparently link together different networks - such as
    Econet. Ethernet. and third party networks - to build up a truly site-wide network
    system. However, AUN can also meet more modest requirements; a network may
    consist of as little as a single segment of Ethernet cable joining two or three
    machines on a benchtop, with a single machine doubling as a file and print server.
    Furthermore, AU N's use of the TCP/IP standard supports the concept of Open
    Systems. Your Acorn machines - such as Level 4 FileServers - can now co-exist on
    the same network as other machines that use TCP/IP - such as UNIX workstations
    and NFS file servers. You can follow this path by using AUN in conjunction with its
    sister product, the TCP/IP Protocol Suite; this is described in an Appendix to this
    Guide.
    Finally, AUN has been designed with an eye to the future. to preserve your
    investment as long as possible. In particular, it has been designed so that as new
    and faster networking technologies become available. support for them can easily
    be added, either by Acorn or by a third party.




                                                                                     1
Using an AUN network




Using an AUN network
                   As stated above. a key feature of the AUN software is that its user interface is the
                   same as that used by existing Econet software. The only change to software that
                   you'll notice is that the network is now referred to as a 'Net' rather than as an
                   'Econet'. Your users can continue to refer to file servers and to print servers by the
                   same names that they've always used.
                   Your investment in your users' ski lls and training is not lost. As you adopt
                   improved networking technology that offers higher speeds and capacity. your users
                   can immediately benefit from and use it. All they'll notice is that things have got
                   faster!
                   The only restriction is that - for certain types of file and print servers -your users
                   may have problems if they refer to them by their two byte net.station numbers rather
                   than by their names. You should ensure your users refer to servers by name.
                   For details on using existing Econet networks and AUN networks. refer to the
                   guides supplied with your computer. such as the RISC OS 3 User Guide.


AUN concepts
                   The basic structure of an AUN site network is one of physically distinct networks.
                   typically associated by location and function with a particular room. department or
                   curriculum area. Adjacent networks are interlinked via gateway stations (described
                   below). which pass messages between the two networks.

           Networks
                   A network is a physical network of a single type (e.g. Ethernet. Econet) . A network is
                   de\imited by any gateway stations used to connect it to.other networks. For more
                   information on gateway stations. see the section below entitled Stations.

                   Network names

                   Each network must have a unique name. Network names are not seen or handled
                   by users; they are o nly used to configure the software for your site.
                   You'll find it easiest if each network's name identifies its location within your site.
                   For example, you may choose to use the name of the department that each
                   network services:
                   compsciA
                   compsciB
                   science
                   art
                   business


2
                                                                           Introduction to AUN




Nets
       A net is a part of a network that appears to the user as a single entity.
       In both Econet and Ethernet, individual segments of a physical network can be
       linked together by a bridge. However, there is a difference between the two:
       •   Two bridged Econets remain distinct from each other, and so constitute two
           distinct nets. Hence in an Econet based network there may be several nets: the
           initial net, and an extra net for every bridge added .
           For an example see the diagram on page 18. The compsciA network is made up
           from nets I , 2 and 3, which are three Econet segments connected by a bridge.
       •   Two bridged Ethernets appears to users to be a single Ethernet, and so
           constitute a single net. Hence in an Ethernet based network there will always
           be one net; in other words. the net and the network are one and the same
           thing.
           For an example see the same diagram on page 18. The science network and net
           129 are identical, and consist of the same two bridged Ethernet segments.

       It is important that you grasp the distinction between a net and a network; this
       guide will rigorously distinguish between the two.

       Net numbers
       Each net must have a unique number.
       For an Econet the net number must be between I and 127.
       •   If the net is a part of a larger Econet network linked together by bridges. its net
           number will already be set in the bridge, and you should use the same net
           number for AUN.
       •   If the net is not connected to any other Econets (i.e. there aren 't any bridges
           on the net) it will not have a net number assigned to it; under native Econet it
           will just use the default net number of 0. However, for AUN you must assign it
           an otherwise unused AUN net number in the permitted range I - 127.
       For types of net other than Econet (e.g. Ethernet) the net number must be in the
       range 128 - 252. If such a net is the only net on the site (i.e. the whole AUN network
       consists of a single non-Econet net. such as Ethernet). you need not set up a net
       number. It will use net number 128 by default, but - since it is the local net for all
       stations -you can also refer to it as net 0, in line with Econet convention.

       Net numbers 0, 253, 254 and 255 are reserved.




                                                                                            3
    AUN concepts




               Stations
                     A station is a computer connected to a net. There are two types of AUN stations.

                     Client stations

                     A client station has a single AUN-configu red network interface with which it is
                     connected to a net.

                     Cl ient stations will form the vast majority of stations in each net. and are typicall y
                     used as personal workstations.

                     Gateway stations

                     A gateway station has two AUN-configu red network interfaces with which it is
                     connected to a net in each adjacent AUN network. It relays messages between
                     these two networks via the interfaces. The networks may be of different physical
                     types (e.g. Ethernet and Econet). There may only be a single gateway between any
                     two networks
                     A gateway station , like a fi le server or a print server, is an important part of your
                     site's network infrastructure. All have important configuration files that must be
                     kept secure from users; they should not normally be used as personal
                     workstations. You can combine some or all of these functions in a single station;
                     see the section entitled Using a station both as a gateway and as a server on page 14.

                     Station number
                     Each station must have a number, which must be between 2 and 254. Station
                     numbers 0, I and 255 are reserved .

                     A station number must be unique on the net(s) to which the station is connected.
                     However, for convenience we recommend that you give each station a number that
                     is unique within your site. You will then be able to move stations from one net to
                     another without station numbers ever clashing. For example, if you have fewer
                     than ten nets on your site you might organise your numbering scheme so that
                     client station numbers on each net increment in units of ten, each net starting
                     from a different base number:

                          Net number                Station numbers

                              1               10, 20, 30, 40, 50, 60, 70, 80 etc.

                              2               11, 21, 31, 41, 51, 61, 71, 81 etc.

                              3               12, 22, 32, 42, 52, 62, 72, 82 etc.

                             128              13, 23, 33, 43, 53, 63, 73, 83 etc.




    4
I
                                                                                         Introduction to AUN




                  A gateway will have the same station number on both connected nets:


                        Net 1                                       Gateway is known to stations
                                                                    on this net as station 1 .2
                                                                    (Net 1, station 2)
                        Gateway connects
                            nets 1 and 128.
                       Station number is 2.
                                                                    Gateway is known to stations
                                                                    on this net as station 128.2
                        Net 128                                     (Net 128, station 2)



                  A gateway station's number must therefo re be unu sed by any other station o n
                  either net. One way t o ensure this is to reserve a range of otherwise unused
                  numbers for use by gateway stations. For example. in the above scheme numbers
                  2 - 9 are free and so cou ld be used for gateways.


    Software
                  The software is suppl ied on a single dise:

                      rut31         ROFS: :Rllll.$            M



                         .I
                        !BootHet
                                      rI
                                   !&ateNag
                                                     ~.
                                                     RERDIE
                                                              l!J


                  The BootNet application is used by client stations. and the Gateway application by
                  gateway station s. Each application contains RISC OS modules. and boot files to
                  load t hem when a computer is first switched on .
                  The README file gives extra informatio n; you should read it.


.   Machine requirements
                  AUN soft ware runs on any Acorn computer with I Mbyte RAM or more. under
                  RISC OS 3 (version 3. 10) o r later.

                  Client stations fitted with a network interface that has an AUN client ROM load all
                  the software from ROM. Other client statio ns must load the software either from an
                  Econet file server o n the same network, or from a loca l disc; a standard 800K floppy
                  disc drive is sufficient.
                  A gateway station will always need to load software from a local disc; again , a
                  single floppy drive is quite adequate for this purpose.



                                                                                                          5
Coexistence with existing machines




            Memory usage
                     The basic AUN softwa re takes up just under 200 Kbytes of memory, including its
                     workspace. If your network stations are only fitted with I Mbyte of memory, you
                     may find that too little memory remains available for your purposes once the AUN
                     software has been loaded . In such cases. you will need to add memory upgrades.

                     Gateway stations
                     A gateway station uses a different. extended version of the AUN software. This
                     requires some 500 Kbytes of memory as a minimum , but can be configured to use
                     more memory if required.


Coexistence with existing machines

            Econet
                     A station connected to Econet can commun icate with other stations connected to
                     the same network whether or not t hey are configured for AUN. Thus:
                     •   Stations not configured with AUN software - such as BBC and Master 128
                         computers - ca n continue to commu nicate with stations and file servers that
                         are AUN-configured - such as Level 4 FileServers.
                     •   Stations configured with AUN software can continue to com municate with
                         stations and file servers that are not AUN-configured - such as Level 3
                         FileServers and FileStores.

                     However, a station connected to Econet can communicate with a station on a
                     different network (i.e. one on the other side of a gateway) only if both stations are
                     configu red with AUN soft ware.

                     Using redundant Econet interfaces
                     Stations t hat do not have their Econet interface configured for AUN may still use it
                     as a native Econet interface. However, there is a restriction: you can do th is either
                     for client stations, or for file servers. but not for both at the same time.             L
                     For example, a client station with an AUN-con figured Ethernet interface may also
                     have a non-AUN-configured Econet interface, so that it can contin ue to access
                     existing FileStores on an adjacent Econet. Alternatively a file server may have both
                     types of interface: you could then access it from BBC machines over an existing
                     Econet. while RISC OS computers access it via AUN over Ethernet.
                     This facility may help you to smooth any transition from Econet to Ethernet.




6
                                                                                    Introduction to AUN




            Ethernet
                  Client stations connected to Ethernet must be configured with AUN software, and
                  can only interact with other AUN-configured stations.


    Coexistence with TCP/IP


-           Adding AUN-configured stations to an existing TCP/IP network
                  Because both TCP/IP protocols and AUN protocols are founded upon the same
                  Internet family of protocols, you can use both over the same physical network. This
                  means that you can connect AUN-configured stations to the same cabling as is
                  used for an existing TCP/IP network, such as a campus-wide Ethernet to which
                  UNIX workstations are connected.
                  The AUN-configured stations will be able to communicate with each other. If you
                  install Acorn's TCP/IP Protocol Suite on these stations they will also be able to
                  communicate with the TCP/IP stations. (The TCP/IP Protocol Suite is available from
                  your Acorn Network Dealer.)

                  For full details of the above, see the chapter entitled Appendix: AUN and TCP/IP on
                  page 65

            Adding NFS file servers to an existing AUN network
                  Just as you can add AUN-configured stations to a network set up for TCP/IP, so you
                  can do the reverse. For example you might wish to add a UNIX workstation such as
                  an NFS file server to an existing AUN network. You can then use the TCP/IP
                  Protocol Suite to access the file server.

                  Again you'll find full details in the chapter entitled Appendix: AUN and TCP/IP on
                  page 65


    The Broadcast Loader
                  In a school environment. the worst network overloading typically occurs at the start
                  of a lesson, when a large number of clients might simultaneously attempt to load
                  the same application from a server. The Broadcast Loader module alleviates this
                  situation (and similar ones) by recognising that multiple stations have requested
                  the same data, allowing the simultaneous transfer of identical data to a large
                  number of clients from a single station. It functions with all types of AUN network.
                  The Broadcast Loader works over an AUN-configured Econet just as it does over
                  native Econet. If you're not already using it. you might like to consider doing so.
                  The software is supplied as a standard part of versions of RISC OS required to run
                  AUN - i.e. RISC OS 3 (version 3.10) or later.


                                                                                                       7
The Broadcast Loader




                   The Broadcast Loader will also work over Ethernet networks within an AUN site.
                   You may find however that it confers little real advantage, both because its
                   mechanism is specifically designed for Econet, and because the higher speed of
                   Ethernet means that you are therefore less likely to get network overloading. We
                   recommend that you don't use the Broadcast Loader over Ethernet. as it slows             .,
                   'normal' data transfers; but you might like to experiment and decide for yourself.

            Enabling or disabling the Broadcast Loader
                   In RISC OS 3 the Broadcast Loader is enabled by default. To disable it (or to
                   re-enable it) use the Configure application ; see the RISC OS 3 User Guide for further
                   details.




8
2             Design and installation of your
              network


                  esigning and installing a network requires considerable expertise and
              D   knowledge, both technical and practical. We strongly recommend that you get
              an Acorn Network Dealer to do this work for you. They have the necessary skills to
              ensure that your network delivers the best possible response across the site.
              avoiding any bad bottlenecks in the system.
              The rest of this chapter will help you to understand the choices avai lable, to
              provide the information that your dealer will need. and hence to mutually reach a
              sensible decision on the layout and future development of your site network. It
              also tells you what limitations there are should you decide to have stations or
              cabling added to existing installations. It is not a tutoria l in network design, nor
              does it tell you how to install a network.


Networking technologies
              The AUN software you have just bought initially provides support for two different
              types of networking: Econet and Ethernet. Econet is Acorn's own low-cost network
              system. whereas Ethernet is a widely adopted system that has become an industry
              standard. The section below compares the two technologies. which will help you
              and your Acorn Network Dealer to make an info rmed decision as to wh ich is best
              for you.

        Relative speeds
              A pair of stations using the AUN software can transfer data over a network at up to
              200 Kbytes/sec. This depends on the speed of the two machines: two stations fitted
              with an ARM3 can transfer data faster than two that are fitted with an ARM2.

              Econet

              However. an Econet is only able to move data at 20 Kbytes/sec. and this limits the
              maximum speed of the AUN software. A single data transfer on an unladen network
              will use all the Econet's available capacity. As more stations simu ltaneously use
              the network. they have to share the network's capacity, and so the data transfer rate
              between machines falls.




                                                                                                  9
Networking technologies




                     Ethernet

                     An Ethernet can transfer data at 1.25 Mbytes/sec. Since this is much faster than the
                     AUN software is able to transfer data, a large number of stations can be
                     simu ltaneously using the network before it slows down.

                     Summary

                     The difference between Econet and Ethernet is a bit like that between a country
                     road and an autobahn. On the former, your speed is limited by the road. and it
                     doesn't take much traffic to cause congestion; on the latter, you can normally drive
                     as fast as you are able, and it takes a lot of t raffic before there's congestion.

            Limitations
                     Both types of network have limitations on them. Some of these are theo retical
                     limits beyond which the network cannot ever work; others are practical limits,
                     beyond which performance degrades to an unacceptable level.

                     Econ et

                    The theoretical maximum length of an Econet segment is l 270m, but we
                    recommend that you do not exceed a cable length of 500m. Connection sockets for
                    stations may be as close together as you like; the lead from the socket to the
                    station should be no longer than 2m.
                    You may in theory connect up to 253 stations to a segment of Econet. However, to
                    get an acceptable performance you should connect no more than 40 8-bit stations
                    (such as BBC Masters). or no more than 10 32-bit stations (i.e. RISC OS stations).
                    The reason you may connect more 8-bit stations is that they t ypically run much
                    smal ler applications, and so transfer less data across the network.
                    The above recommendations are general isations; they assume that the stations
                    are in simulta neous use, and always use remote storage (such as a fi le server).
                    They are exactly the same considerat ions as apply to an existing native Econet.
                    You can connect more stations and still get a reasonable response if you make use
                    of local storage, or if th e stations' use of remote storage is staggered. Using the
                    Broadcast Loader may also help reduce peak network loading; see t he section
                    entitled The Broadcast Loader on page 7. Your Acorn Network Dealer will have much
                    more experi ence of Econet design, and can give you alternative solutions and
                    precise recom mendations to match your individua l needs.
                    An important difference between Econet and Ethernet is that Econet needs a clock
                    signal to be provided by a clock box. Without this signal the network will not work at
                    all ; if the quality of the clock signa l degrades, so wil l the performance of the
                    Econet. which can make fault-fi nding difficult.



10
                                                            Design and installation of your network




           Ethernet

           There are three types of Ethernet: thick Ethernet (also known as I OBASE5). thin
           Ethernet (also known as Cheapernet. or as I OBASE2). and twisted-pair Ethernet (also
           known as I OBASET). The main differences are:

           • Thick Ethernet cable segments can be up to 500m long, and may have up to
             100 connections made to them. Connections must be at least 2.5m apart.


-              The cable is thick. and so is relatively inflexible; its minimum radius of
               curvature is about 25cm . It is very resilient to physical damage and to electrical
               interference.

           • Thin Ethernet cable segments can only be up to l 85m long, and may only have
             up to 30 connections made to them, as close together as 0.5m apart. However,
               this is a theoretical maximum, and we recommend that to get acceptable
               performance you connect no more than 20 stations to a single segment.
               The cable is thin, and so is comparative ly flexible.

           • Twisted-pair   Ethernet differs funda.mentally from the other two types in that it
             is a star network rather than a bus network. This means that instead of there being
               a single length of cable to which all computers connect. each station must
               have its own length of cabling which pl ugs into a centra l hub box.
               Each cable may be up to I OOm long; each hub can support up to 12 stations.
               The cable is thin and flexible, and is similar to telephone cables.
           All types of Ethernet cable can transfer data at the same rate.
           An Ethernet is entirely passive, and unlike Econet does not require a clock signal.

    Cost
           As with most things, you get what you pay for!

           Econ et

           The cabling used by Econet costs a similar amoun t to that used for thin Ethernet.
           The cost of Econet interfaces is significantly less than for Ethernet interfaces, but
           the speed of the network and the number of stations that can reasonably use the
           network at the same time is also less.




                                                                                               11
    Networking technologies




                         Ethernet

                         The cost of Ethernet cabling varies:
                        •     Thick Ethernet cabling is the most expensive of all. but it can support the
                              greatest number of machines over the longest length . and is also the most
                              rugged type.
                        •     The cabling for thin Ethernet (as befits its alternative name of Cheapernet) is
                              less expensive than that for thick Ethernet. but cannot support as many
                              stations over as long a length of cabling as thick Ethernet can.
                        •     Twisted-pair Ethernet cabling is the cheapest of all, but a hub device is
                              required for every 8 - 12 stations. which adds to the cost.

                         The ruggedness and long maximum length of thick Ethernet makes it the most
                         suitable cabling for outside. should you have to connect together buildings on a
                         campus-style site. In general thin and twisted-pair Ethernet are more suited to
                         indoor use, for which they are now the norm. Various ways of protecting the cable
                         from damage - accidental or otherwise - are available from Ethernet suppliers.
                         Ethernet interfaces vary in capability, size and cost. Factors to consider are:
                        •     Provision of an AUN client ROM:
                              If the interface has an AUN client ROM, a client station does not need to load
                              the AUN software from disc or from a file server.
                        •     Type(s) of cabltng supported:
                              Obviously your interface must be able to connect to the cabling you insta ll!
                              Some interfaces provide two types of socket. and you can choose which of
                              them you use, giving you flexibility in your choice of cabling Others may only
                              provide a single socket. to reduce their cost and/or their size.
                        •     Type of expansion slot required:
                              Some interfaces are the right size for the expansion sockets on the backplane
                              of larger computers (such as the A400 series or the A5000). Others are suitable
                              for the internal expansion slot in smaller RISC OS computers (such as the
                              A3000)
                                                                                                                  .,.l
                         You should check with your Acorn supplier which types are currently available for
                         RISC OS computers

                Future developments in networking technologies
                        Only a very small part of the AUN software handles hardware interfaces. The
                        software for each type of interface is held in its own driver module, and extra modules
                        can easily be added. Thus as new technology such as fibre optic or cordless
                        networking becomes available, support for it can easily be added to AUN, either by
                        Acorn or by a third party.



    12

•
                                                                     Design and installation of your network




     Cabling
                     You must use the correct standard of cabling for the type of network you choose.
                     Resist the temptation to install a cheaper grade of cable which is superficially
                     similar to the specified grade. as your network will not work properly. For example,
                     you mustn't try to run Ethernet over coaxia l cable designed for use with TV aerials,
                     even though it may appear similar to the coaxial cable used for thick Ethernet.


-                    Again , your Acorn Network Dealer can advise you about the correct specification of
                     cable to use.


     Topology

                Backbone networks
                     A backbone network is used to interlink departmental networks. There are two
                     main reasons why you might need to install one:
                     •   When two networks are not physically close enough to connect them using a
                         gateway station .
                     •   When traffic between non-adjacent networks is starting to overload any
                         intervening networks.
                         For example, see the diagram of a four-network site on page I 7. If you were to
                         send a message from the compsciA network to the art network. it would need to
                         traverse the compsciB and business networks. If such messages were frequently
                         sent. the response of the compsciB and business networks would suffer.
                     A backbone network is likely to ca rry a large amount of network t raffic and will
                     therefore typically use Ethernet rather than Econet. (It is also likely to be the most
                     inaccessible of your networks. and hence the hardest to later upgrade; it's best to
                     get it right first time.) Correct design and installation of the backbone network is
                     crucia l to the success of a who le site network.
                     The precise layout of your backbone network will depend upon both the
                     architectural plan of your individual site. and the desired extent of the integrated
                     network. In small sites a segment of thin Ethernet will usually suffice; a larger site
                     may require too long a cable run to use t hin Ethernet. and so a long segment of
                     thick Ethernet may be used; the largest sites may require a more complex structure
·-                   still. that uses risers. multiport repeaters and multiple thin Ethernet segments.
                     Again. your Acorn Network dealer can advise you on this.
                     There's nothing special about the network name or net number you use for a
                     backbone network; so far as the AUN software's concerned , it's just another
                     network.




                                                                                                        13
Network stations




             Positioning gateway stations
                   In designing your network, you must take care to ensure that the gateways you
                   install between networks do not form a loop. If they do, your network will not work
                   correctly.
                   You must always bear in mind that gateway stations are potential bottlenecks in
                   your site's flow of data . Try to design your network to minim ise the flow of data
                   through gateways, keeping major resources on the network where they wi ll be
                   used. In particular. try to keep large applications on local file servers.


Network stations
                   The earlier chapter entitled Introduction to AUN detailed the machine requirements
                   for AUN, and the way in which AUN-configured stations interact with non
                   AUN-configured stations; see respectively the sections entitled Machine requirements
                   on page 5, and Coexistence with existing machines on page 6.
                   An ideal client station would be fitted with a network interface having an AUN
                   client ROM. It can then load all the AUN software from ROM, and so doesn't
                   require a boot disc. You'l l find it preferable to have at least 2 Mbytes of memory
                   fitted, so there's sti ll plenty of memory free for applications after the AUN software
                   has been loaded. Finally, you might like to consider buying ARM3 based machines
                   (such as the A5000) for demanding tasks such as DTP or CAD.

            Using a station both as a gateway and as a server
                   You can use a station both as a gateway and as a file and/or print server. Combining
                   these functions makes a lot of sense:
                   •   It saves you the expense of buying a separate machine for each function.
                   •   It combines all your important network resources in a single mach ine, which is
                       easier to keep securely out of your users' way.
                   Obviously to function as a file or print server such a machine must be fitted with a
                   hard disc.
                   The load placed on one function will inevitably impact upon the performance of
                   the others. You should where possible try to balance the relative importance of
                   these functions throughout your network, so a machine which expects relatively
                   little gateway traffic may be considered to be primarily a server. and vice-versa.
                   You will get significantly better performance from a machine fitted with an ARM3
                   processor - such as an A5000 - than you will with one that is only fitted with the
                   slower ARM2 processor. The more heavily used a machine is. the more important
                   this is to the network's overall performance. Thus a machine that is used both as a



14
                                                                Design and installation of your network




                 file server and as an important gateway would greatly benefit from having an
                 ARM3, whereas a little used gateway that doesn't act as a file server could well
                 make do with an ARM2.

                 Even with an ARM3. if you're over-ambitious - say trying to combine all three
                 functions on a single machine -you may find that there is too much traffic for the
                 mach ine to adequately cope.


Infrastructure

         Installing new networks
                 If you're installing a completely new site network. you should consider carefully
                 which networking technology to use from those that currently support AUN. Try to
                 balance its cost against its performance (see the section entitled Networking
                 technologies on page 9) . Remember to consider your future needs. so that you don't
                 end up having to upgrade too soon after you purchase.
                 The same considerations apply when you are adding a new network to an existing
                 site network. Choose the networking technology to use accordingly. Remember
                 that under AUN you're not limited to the types of network cabling you're already
                 using.

                 There are fewer constraints on the layout of a completely new site network than
                 there are when you have to incorporate existing networks. Consequently you have
                 a far wider choice of layouts. For example. a single site-wide Ethernet may well
                 prove most appropriate. possibly incorporating specialist Ethernet hardware such
                 as bridges. multiport repeaters, and risers. You should take the advice of your
                 Acorn Network Dealer; there are far more options than we can outline here.

         Upgrading existing Econet networks
                 An existing Econet cluster with RISC OS stations already has the necessary
                 infrastructure to use it as an AUN network. All you need do to upgrade it is to
                 install the AUN software. To connect it to other AUN networks. you will need to set
                 up a gateway. If you have an existing Level 4 FileServer or Spooler it's preferable
                 that you use it for this purpose. but you can use any other client station instead.
                 As funds become available. you can upgrade an existing Econet network to use
                 Ethernet instead. To do this you will need to replace the existing cabling, and to
                 add interfaces to each machine.

                 An example
                 As an example. let's look at how an existing set of Econet networks on a site might
                 be upgraded to form part of a site-wide AUN network.



                                                                                                    15
Infrastructure




                 Initially our example network consists of three Econet nets in the computer
                 science block, connected by bridges. A further separate net exists in the art block:



                                          compsciA
                                           Econ et




                                                                   art
                                                                 Econ et



                 At this stage there's no point in using AUN, because all networks are Econet. and
                 so wi ll always use native Econet even with AUN installed. Let's assume that a new
                 Ethernet network is installed in the computer science block; this, of course, must
                 use AUN. At this point the existing computer science Econets are converted to use
                 AUN, and a gateway is added between the two computer science networks so that
                 they can commun icate with each other. The art block's Econet still uses native
                 Econet, and remains isolated:



                                          compsciA                                    compsciB
                                           Econet                                      Ethernet




                                                                   art
                                                                 Econ et




16
                                                             Design and installation of your network




    As a next step. the business studies department installs an Ethernet. Because this
    is near to the art block. the opportunity is taken to convert the art department's
    Econet to use AUN and to install a gateway from it to the rest of the site network:


                                  compsciA                                         compsciB
                   _,......._      Econ et
                                             ,.....,                                Ethernet


-
                                                       ..•




                                                                                       rl


                                                                art                business
                                                              Econet               Ethernet




    Fi nally the science department add t wo bridged Ethernet segments. By th is stage a
    backbone network has also become necessary:


                                  compsciA                                         compsciB

                   ..•   ,.....    Eco net
                                             .,-,.                                  Ethernet




                                                                art                business
                                                              Econet               Ethernet




    This stage of our example is shown in more detail overleaf; it is used as an example
    throughout the rest of th is guide.




                                                                                                17
Infrastructure




          U                                    D                        -U                                       D-
        -u                     Net1            D-                       -U                     Net2              D
          u                                    D-                       -U                                       11--
                    ~ ~~                                   -- -~·-··                ~~~




                                                             Net 131




                                                                                                                 science
                                                                                                                 Network

                         I
                    ,-       . ,- I . ,- I •               r--r   '--               ,-
                                                                                         I
                                                                                             . ,- I . ,- I   •

                                                                              -                                   --
                                               11 ~
              ;-'




                                                                                                                        -
                                               •-
        I--                                                             I--




              -
              ;-'                              .--
                                                                              --                                   --
                                                  I
                                                       ~
                                                             Net 129    I--                                             -
              -
              ;-'
                                                -
                                               ,..._
                                                                              ---                                  --
                                                  I
                                                                                                                        -
              l                                 -                             -                                    -


18
                                 Design and installation of your network




-0                      D-
 0         Net 3
                        O-           Net 128



-0                      D-
                      compsciA                       compsciB
                       Network

                                   I ~J               Network



             backbone Network




 I   J.I
     4\
                          art
                       Network
                                                      business
                                                      Network




           Neta                      Net 130




                                                                    19
     -
     j




20
    3   Installing the software


            his chapter tells you how to set up a client or gateway station on an
        T   AUN-configured network. It also gives you guidelines o n how to use the station
        as a Level 4 FileServer and/or Spooler. If you are using AUN protocols over an
        existing TCP/IP network, you need to set up the software in a different way; see the
        Appendix: AUN and TCP/IP on page 65.
        Before you ca n set up the software, you must first have installed your network
        cabling You must also have assigned names to each network, and numbers to
        each net and station. For guidance on thi s, see the earlier chapters of this Guide.
        This chapter assumes you know how to perform basic operations on the RISC OS
        desktop; if you don't already know this, you shou ld see the manuals supplied with
        your computers.




-

                                                                                          21
ROM based client stations




ROM based client stations
                     Some cl ient st ati ons are able to load all t he necessary softwa re fro m ROM, and do
                     not need t o use a disc. Such stations must be:
                     •      suitable to ru n AUN (i.e. fi tted wit h I Mbyte RAM o r more, and RISC OS 3
                            (version 3. 10) or lat er)
                     •      fi tt ed with a network interface t hat has an AUN client ROM
                                                                                                                ....
                     •      connected to an AUN-configured network.
                     Set t ing up a ROM based cl ient station is simple. You merely have to configu re t he
                     st at ion to boot fro m ROM, and t o set the stat ion's nu mber

                     Configure the station to load the software from ROM
                     You must configure th e stati on to load the AUN soft ware fro m ROM:

                     *Configure BootNet On
                     For full details of the *Configure BootNet command. see page 44.

                     Set the station's number

                     You also need to set t he station's number using the SetStatio n comma nd. You can
                     run SetSt atio n by double-cl icking o n its icon; a window appea rs prompti ng you fo r
                     the new statio n number. If you decide you do not wish to change t he statio n
                     number. press the Esc key. For full details of t he Set Station com mand, see page 53.




22
                                                                                  Installing the software




    Econet based client stations
                 Econet based client stations that do not have an AUN client ROM can load the
                 software from a local Econet file server (i.e. one that is connected to the same
                 Econet network as the cl ient). This section describes how to set up the client
                 station to boot from the file server, and how to set up the file server itself.


-                If you prefer. you can set up such stations to load the software from a local disc; see
                 the section entitled Disc based stations on page 25.

          Ensure the station's configuration is correct

                 Configure the station to boot correctly

                 You need to ensure that the station's configuration settings are correct. so that the
                 station will auto-boot from the file server. The necessary commands are:
                 *Configure Filesystem Net
                 *Configure FS file_server
                 *Configure Language 0
                 *Configure Boot
                 where file_server is t he name of the file server from which you are booting.

                 Set the station's number

                 You also need to set the station's number using the SetStation command. You can
                 run SetStation by double-clicking on its icon; a window appears prompting you fo r
                 the new station number. If you decide you do not wish to change the station
                 num ber. press the Esc key. For full details of the SetStation command, see page 53.

          Set up the file server
                 To set up the file server you need to do the following:
                     Create a user named Boot. ensuring that you set its boot option to Run .
                 2   Copy the BootNet application to the Boot user's home directory.
                     You do not need to alter the application in any way, as the distributed version
                     is pre-configured to set up Econet as the AUN-configu red network interface.
                 3   Copy the Arm Boot appl ication from the Extras directory of the Level 4
                     FileServer distribution disc to the Boot user's home directory.
                 4   Open the Arm Boot application di rectory by holding down the Shift key whi le
                     you double-click on its icon .




                                                                                                    23
    Econet based client stations




                          5   Edit the PreDesktop file :
                              •    Load it into Edit by dragging its icon to the Edit icon on the icon bar.
                              •    Following the instructions in the file. edit it so that it runs the BootNet
                                   application .
                              •    Save the edited PreDesktop file. overwriting the original.
                          For more complete information on file server configu ration and management, see
                          the Level 4 FileServer Manager's Guide.




                                                                                                                 ...:.




    24

•
                                                                                 Installing the software




Disc based stations
              This final part of the chapter describes how to set up the AUN software for a station
              that is loading it from disc, whether it be a client station or a gateway station.


Using discs
              In setting up disc based stations you'll need to alter the software. You must not
              alter the distribution disc itself; always work on a copy of it.

              The instructions in this part tell you how to alter the software to set up a single
              station. In practice, you'll find yourself repeating many of the changes for every
              station on your site, or on a particular network. We suggest that rather than
              repeating the same work, you create several 'levels' of 'master' discs.

                                                r-1 Distribution
                                                llii] disc
                                                     Site-specific
                                                     changes
                           I                                               I
                                Master                                           Master

                        ~       disc for
                                gateways                                 ~       disc for
                                                                                 clients

                            Gateway-specific                                   Net-specific
                            changes                                            changes

                                                              Master
                                                              disc for
                                                              each net

                                                                               Client-specific
                                                                               changes

                                                              Disc
                                                              for each
                                                              client

              In the example above:
              •   You would take two copies of the d istribution disc, and make any changes you
                  need to make for all stations on your site. This would give you two master
                  discs: one for clients. and one for gateways.
              •   You wou ld then take the master d isc for gateways, and alter copies of that to
                  give you discs suitable for each individual gateway.



                                                                                                   25
Client installation




                      •   Likewise, you would take the master disc for clients, and alter copies of that to
                          give you master discs suitable for the clients on each individual net.
                      •   If your client stations will be loading t he software from disc rather than from a
                          local Econet file server. you would finally make cop ies o f t he master for a
                          particular net to give t he disc for each cl ient.                                      -··
                          Typical ly clients on a given net wi ll have a simi lar hardware configuration, and
                          load the same software at boot time, so few- if any- changes would be
                          needed at this stage.

                      We suggest t hat you use asim ilar scheme for your site. It's best if you read through
                      this chapter, and th en devise a plan suited to you r site. In doing so. you should try
                      to make as little work for you rself as possible. If you can see a way of only making a
                      change once, do so.

               Naming and labelling discs
                      As you ca n see from the above example, you can easily end up with many subtly
                      different discs, particularly if all your stations install the software from floppy disc.
                      It's important t hat you can distinguish between these discs. Give each disc an
                      appropriate name by choos ing Name disc from the floppy disc d rive's icon bar
                      menu. You might base these names on the net or station numbers by which the
                      disc is to be used. You shou ld also label each disc.


Client installation
                      This section tells you th e steps needed to install the AUN software on a cl ient
                      statio n that needs to load the software from disc.

              Configure the BootNet application
                      The BootNet application needs to be set up to configu re the correct network
                      interface for AUN. The application is suppl ied already set up to use a mach ine's
                      Econet interface, so you don't need to alter it unless you'll be using some other
                      interface.

                      Summary

                      Pa rts of the application you may need to change are:
                      •   The !Configure file, wh ich sets what type of network interface you wish to
                          configure for AUN , and hence what driver to load.
                          You wi ll need to edit this file so that the AUN software loads the driver for you r
                          network interface.




26
                                                                      Installing the software




    •   The Drivers subdirectory, which contains driver modules for network
        interfaces.
        If you use a third party AUN-compatible network interface that provides its
        driver software on disc. you will need to add that driver to those already in t he
        Drivers directory.
    You must not alter any other parts of the appl icatio n.

    Making the changes
        Load Edit onto the icon bar - if it's not already loaded.
    2   Open the BootNet application directory by holding down the Shift key while
        you double-click on its icon.
    3   If yo u have a third-party network interface fitted t hat has a d isc-based driver.
        add that driver to t he Drivers subdirectory:
        •   Open the directory display that shows the third-party driver.
        •   Open the Drivers subdirectory of the BootNet application by
            double-clicking on its icon.
        •   Drag t he thi rd-party driver fro m its directory display to the
            'BootN et. Drivers di rectory.
        Take note of t he name of the driver; you'l l need to know this for the next step.
    4   Edit the !Configure file:
        •   Load it into Edit by dragging its icon to the Edit icon on the icon bar.
        •   Change the word EconetA in the line:
            set Net$Device EconetA
            to t he name of the driver for the station's network interface. The names of
            current Acorn d rivers are:

                 Name                   Driver for:

                EconetA          Acorn Econet   (the default)

-                Ether1

                 Ether2
                                      Acorn Ethernet I

                                      Acorn Ethernet 11


            For third party network interfaces you should refer to the documentation
            supplied, which shou ld give the correct driver name.
        •   Save the ed ited !Configure file, overwriting the original.




                                                                                         27
Gateway installation




                       You can ignore the next section. which tells you how to install a gateway station. If
                       you intend using the client station as a Level 4 FileServer and/or Spooler, you
                       should go on to the section entitled Setting up Level 4 FileServers and Spoolers o n
                       page 35. Otherwise you shou ld turn to the section entitled Loading the software on
                       page 36.


Gateway installation
                       Gateway stations load the AUN software using the Gateway application, which
                       must be stored on a local disc. This section tells you the steps needed to install the
                                                                                                                    -
                       software on a gateway station.
                       You will not need to install the Gateway application at all if you are setting up a
                       si ngle standa lone network. such as a system using only Ethernet. The gateway
                       application is only needed to link together two different networks. For a more
                       detailed explanation , see the section entitled Gateway stations on page 4.

             Create the Gateway application's Map file
                       The file !Gateway.Files.Map contains the 'map' of yo ur entire AUN site network,
                       defining its layout to the AUN software . The gateway station uses information
                       extracted from this file to work out the correct route to use to send data between
                       different parts of the site network.

                       The Map file must always be identical on every gateway station in the site
                       network. If it is not. station s in different parts of your site will have different ideas
                       of its layout, and so will have problems commun icating with each other. We
                       strongly recommend that you make a master copy of the Map file for your site, and
                       then copy that to each gateway station.

                       Format of the Map file

                       The format of the Map file is simple: each line lists the name of one network, and
                       the number(s) of the net(s) that make up that network. You may use the 'I'
                       character to introduce a comment. Thus the general format is:
                       I comment
                       network_ name     net_ number net_ number
                                         net_number                  I C0171fflent
                       network_ name     net_n umber                 I etc

                       The o rder in which you give the networks doesn't matter- so long, of cou rse. as it's
                       the same across your site. There should be at least two lines, since if your site has
                       o nly one network you don't need to use gateways.




28
                                                                       Installing the software




    As an example. here's the file for the site illustrated on page 18:
    I Example : Large site network containing 5 dept networks linked via backbone

    compsciA            1 2 3                       I old compblock econet (2 bridges)
    compsciB            128                           compblock Ethernet
    science             129                           science Ethernet
    art                 4                             art room econet
    business            130                           business studies ethernet


-   backbone

    Editing the Map file
                        131                         I backbone ethernet



    You will need to edit the Map file to make a master copy that matches the layout of
    your site's netwo rk. To do so:
        Load Edit onto the icon bar - if it's not already loaded.
    2   Open the Gateway application directory by holding down the Shift key while
        you double-click on its icon.
    3   Open the Files subdirectory of the Gateway application by double-clicking on
        its icon .
    4   Edit the Map file:
        •      Load it into Edit by dragging its icon to the Edit icon on t he icon bar.
        •      Edit it so that it specifies the map of you r site.
        •      Save the edited Map file. overwriting the original.
    If you have any other gateway stations. you should take a copy of the master file
    you 've just created. and use that to replace the other gateways' existing Map files:

    Changing existing Map files

    If you ever need to cha nge the Map file - for example if you add a new net - you
    must ensu re that you do not have gateways using the new Map file connected to
    your network at t he same time as ones still using the old Map file. The best way to
    ensure this is:
        For each gateway station:
        •   Shut it down by choosi ng Shutdown from the Task Manager's icon bar
            menu .
        •      Restart the station. preventing it from running the Gateway application.
               (The easiest way to do this is to prevent the station from running its boot
               file by holding down the Shift key.)
        This effectively isolates all the gateway stations from the network whi lst you
        update their Map files.




                                                                                           29
Gateway installation




                       2    Make a working copy of the old Map file, and update it to make a new master
                            Map that specifies the new layout of your site.
                       3    Update all the gateway stations' Map files by overwriting the old file with the
                            new master.
                       4    Restart all the gateway stations as normal. so that the Gateway application
                            runs.

                       You don't need to power down client stations while you make these changes, but
                       since the client stations won't know of any changes until they're next restarted, you
                       might prefer to do so. If you do get any problems with client stations after you've
                       changed the Map files you should just restart them.

             Create the Gateway application's Configure file
                       The file !Gateway.Files.Configure contains AUN configuration information for an
                       individual gateway. The gateway uses the information in this file to work out its
                       own relative position within the site network described in the Map file.

                       Whereas the Map file must be the same throughout the system, the Configure file
                       must be different on each gateway station. If you ever find two identical Configure
                       files on your system, each of which correctly specifies its gateway, then your
                       network will contain a loop and hence its design is flawed.

                       The format of a Configure file is again simple. It consists of two lines. each of which
                       specifies one of the station's two interfaces. and the name of the network to which
                       it is connected. As with Map files, you can use the ·1· character to introduce a
                       comment

                       Network interfaces other than Ethernet are specified by their slot number in the
                       expansion card backplane.

                       For larger stations such as the A400 series or the A5000, the top left card (seen
                       from the back of the computer) is slot 0, and the numbers increase from left to
                       right. top to bottom - the same order as you would read a book. For example:

                                .               .           .
                                                            - 0[8]:
                                                            ••                  Slot 0       Slot 1
                               Slot 0         Slot 1
                               Slot 2         Slot 3                            Slot 2       Slot 3
                           . 000 el 0 el \w:::::::::.•I Q                      0 c:::::=J 0 OOoO
                                                                - 1   -                               -
                                 A400 series: rear view                   A5000: rear view




30
                                                                         Installing the software




     For smaller stations such as the A3000, the external expa nsion card slot is slot 0,
     and the internal expansion ca rd slot is slot I :


                                         IJ
         ~                ~
                               Slot 1
             Slot 0
         :::::==='-=D::___-;0 O ~" D 0

               A3000 series: rear view

·-   The format of a Configure file varies depending on whether or not the gateway uses
     an Econet interface. For a gateway with an Econet interface the format is:
     Econ et              is network_name
     Slot n               is network_name

     For example:
         Example! :
               network compsciA is Econet ;
               network backbone i s Ethernet .

     Econet               is compsciA
     Slot 0               is backbone

     For a gateway with no Econet interface the forrnat is:
     Slot rn              is network_ name
     Slot n               is network_name

     For example:
         Example2 :
               network compsciB is Ethernet ;
               network backbone is Ethernet .

     Slot 0               is compsciB
                                                •
     Slot 1               is backbone

     Editing the Configure file

     You will need to edit the Configure file so it specifies the position within the site
     network of the one particular gateway you are setting up. To do so:
             Load Edit onto the icon bar - if it's not already loaded.
     2       Open the Gateway application directory by holding down the Shift key while
             you double-click on its icon.
     3       Open the Fi les subdirectory of the Gateway application by double-clicking on
             its icon.




                                                                                            31
Gateway installation




                       4   Edit the Configure file:
                           •    Load it into Edit by dragging its icon to the Edit icon on the icon bar.
                           •    Edit it so it specifies the relative position of the gateway within the site.
                           •   Save the edited Configure file. overwriting the original.
                       You must take special care to ensure that this file is correct. In particu lar. if you
                       have a gateway with two identical network interfaces. it's easy to connect them the
                       wrong way round . The cabling for each network must be plugged into the correct            -,.-.
                       interface.

             Configure the Gateway application

                       Network interfaces

                       Although gateway stations must load the Gateway applicat ion from disc. it can still
                       load the driver for an interface from an AUN client ROM - if the interface has one.

                       As supplied. the Gateway application is set up to use two interfaces fitted with
                       AUN client ROMs. You will need to alter the application if this is not correct.
                       possibly also adding driver modules for third party network interfaces- just as with
                       the BootNet application .

                       Memory usage

                       You may also wish to alter the amount of memory allocated to the Gateway
                       application. particularly if the gateway is expected to be very busy. For example.
                       this may be necessary if the gateway connects a fast network (such as Ethernet) to
                       a busy slower network (such as Econet). Because data messages wi ll arrive on the
                       faster network much more rapidly than they can be placed on the slower one. the
                       gateway may have to queue (or buffer) large numbers of messages in RAM.
                       As supplied, the Gateway application is configured to allocate 256Kbytes to
                       buffering data. It runs comfortably on a l Mbyte machine. If your gateway station
                       has memory over and above this I Mbyte, we recommend that you put it to good
                       use:
                       •   If the station is to be used solely as a gateway, you should allocate all this
                           extra memory to the Gateway application.
                       •   If the station is also to function as a Level 4 FileServer, you should allocate half
                           the machine's memory to the Gateway application, and leave half free for the
                           FileServer.
                       •   If the station is also to function as a Spooler, you shou ld allocate 500Kbytes to
                           the Spooler, and allocate the rest of the memory to the gateway application.




32
                                                                         Installing the software




      •    If the station is also to function both as a Level 4 FileServer and as a Spooler,
           you should allocate 500Kbytes to the Spooler. half the remaining memory to
           the Gateway application, and the other half to the FileServer.

      This leads to these buffer sizes:



,._       Memory allocated
           to Gateway app
                                  Unused memory
                                 with default buffer
                                                             Recommended buffer size

               1 Mbyte                    some                 256K    (default)

              2 Mbytes               over 1 Mbyte             1280K    (default+ 1 Mbyte)

              3 Mbytes               over 2 Mbytes            2304K    (default+ 2 Mbytes)

              4 Mbytes               over 3 Mbytes            3328K    (default+ 3 Mbytes)


      As you use the network, you may find that the buffer size requires tuning,
      depending on the relative levels of use of the different functions provided by the
      gateway station.

      Summary

      Parts of the application you may need to change are:
      •    The !Configure file, which sets what type(s) of network interface you wish to
           configure for AUN, and hence what driver(s) to load. It also sets the amount of
           memory Lo use for buffering data messages.
           You will need to edit this file if you are using any network interface(s) wh ich do
           not have an AUN client ROM, or if you wish to allocate extra memory for
           buffering data.
      •    The Drivers subdirectory, which contains driver modules for network
           interfaces.
           If you use a third party AUN-compatib le network interface that provides its
           driver software on d isc. you will need to add that driver to those al ready in the
           Drivers directory.

      Making the changes
           Load Edit onto the icon bar - if it's not already loaded.
      2    Open the Gateway application directory by holding down the Shift key wh ile
           you double-click on its icon.




                                                                                             33
Gateway installation




                       3   If you have a third-party network interface fitted that has a disc-based d river.
                           add that driver to the Drivers subdirectory:
                           •   Open the directory display that shows the third-party driver.
                           •   Open the Dri vers subdirectory of the Gateway applicati on by
                               double-clicking o n its icon.                                                    ' i\.

                           •   Drag the third-party driver from its directory display to the
                               !Gateway.Drivers directory.
                           Take note of the name of the driver; you' ll need to know this for the next step.
                                                                                                                .-
                       4   Edit the !Configure file :
                           •   Load it into Edit by dragging its icon to the Ed it icon o n the icon bar.
                           •   If one of you r gateway stati on's network interfaces doesn't have an AUN
                               client ROM, change the double quotes in the line:
                               set Net$Device ""
                               to the name of its d river. The names of cu rrent Acorn drivers are:

                                    Name                  Driver for:

                                   EconetA               Acorn Econet

                                    Ether1              Acorn Ethernet I

                                    Ether2          Acorn Ethernet II


                               For third party network interfaces you shou ld refer to the documentation
                               supplied, which should give the correct driver name.
                           •   If your gateway station's other network interface requires a different driver,
                               and it doesn't have an AUN client ROM. you need to change simi larly the
                               line:
                               set Net$DeviceB ""
                           •   If you wish to change the default amount of memory allocated to buffering
                               data. change the line:
                               set Net$Memory 256K
                               to specify the new amount, which must be given in Kilobytes.
                           •   Save the edited !Configure file. overwriting the original.
                       Unless you intend using the gateway station as a Level 4 FileServer and/or Spooler.
                       you should go on to the section entitled Loading the software on page 36.




34
                                                                                   Installing the software




Setting up Level 4 FileServers and Spoolers
               A Level 4 FileServer or Spooler connected to an AUN net must be configured eit her
               as a client or as a gateway. For details of how to do this refer to the section entitled
               Client installation on page 26 or the section entitled Gateway installation on page 28. By
               the way, you can find some guidance on using a Level 4 FileServer or Spooler as a
               gateway in the section entitled Using a station botfr as a gateway and as a server on
               page 14.

         Upgrading old software
               There are two variants of the Level 4 FileServer software: an o ld non-AUN variant,
               and the current AUN -supporting variant. You can distinguish the two variants by
               the icons they use:




                        Current AUN-supporting variant               Old non-AUN variant

               If you have the old non-AUN Level 4 FileServer you should upgrade to the
               AUN-supporting variant.

               Likewise. you shou ld upgrade any old versions of the Spooler application to t he
               AUN-support ing variant. (In this case. there's no difference between the different
               versions' icons.)

               Both these applications will normal ly be bundled with the AUN software. together
               wit h the Level 4 FileServer Network Manager's Guide which gives fu ll insta llation
               instructions.




                                                                                                     35
Loading the software




Loading the software
                       Having installed the AUN software you then need to set up the station to load the
                       software from the disc. This section describes how to set up the station itself.

                       Using other locations for the software

                       The descriptions below assume you've installed the software in the root d irectory,         \
                       as recommended in this chapter. If you've installed any of the software in di fferent
                                                                                                                 -~--
                       locations you should, of cou rse, alter any pathnames below that are incorrect.

            Set up a desktop boot file
                       We recommend that you load the AUN software from a desktop boot file that is run
                       at power on. You'll need to add the necessary commands to an existing desktop
                       boot file by hand .
                       If you don't already use a desktop boot fi le. follow the instructions in the RISC OS
                       3 User Guide to create one, ensuring that you turn on the Auto boot option.

                       Add a command to run the AUN application

                       Add a command in the desktop boot file to run t he relevant AUN application -
                       either BootNet for a client station. or Gateway for a gateway station. For example:
                       Run $. ! BootNet

                       or:

                       Run $ . ! Gateway

                       This command must be before any other command that accesses the net (such as
                       one to log on to a file server). Adding the command by hand ensures it's in the right
                       order.
                       Again. you'll find extra help on how to edit a desktop boot fi le in the RISC OS 3 User
                       Gu ide.
                       Your users could accidental ly overwrite the desktop boot file by saving one
                       themselves. The new file wouldn't load the AUN software; obviously this would be
                       a problem. You can prevent your desktop boot file from being overwritten by                \
                       changing its access permission so that it is locked and read-only. Select the file,
                       and then use the Access dialogue box on the Filer's File 'bootfile' submenu.
                                                                                                                  l




36
                                                                             Installing the software




            Using a boot file on a file server

            Remember that you can also set up each file server to run a boot file whenever
            users log on . If you wish to set up the same environment for all your users, you'll
            probably find it best not to do this in each station's desktop boot file. Instead you
            can use the station's desktop boot file just to load the AUN software and log on to
\           a file server. and then use a boot file on that file server to set up everything else.
           The advantage of this method is that the commands that set up the environment -
           and hence that you're most likely to need to change - are held in a far more
           conven ient location. You'll find it much easier to edit a single boot file on a file
           server that you can access over the net, than to edit multiple desktop boot files
           that you can on ly access in situ .

            Starting the Level 4 FileServer and/or Spooler software

           If you're using the Level 4 FileServer and/or Spooler software, you must start it
           after the AUN software has been run - just as you must any other networking
           software. The AUN software should be run at boot time. so this wi ll only be an
           issue if you also wish to load the server software at boot time.
            For details of the commands you need to use to start the server software. see the
            Level 4 FileServer Network Manager's Guide.

     Ensure the station's configuration is correct
           Configure the station not to load the software from ROM

           Gateway stations fitted with an AUN client ROM must be configured not to load
           the software from ROM :

            *Configure BootNet Off
           (Ci'ient stations fitted with an AUN client ROM shou ld load their software from the
           ROM. See the earlier- separate - instru ctions in the section entitled ROM based
           client stations on page 22.)
            For full details of the *Configure BootNet command. see page 44.



'r         Set the station's number

           You also need to set the station's number using the SetStation command. You can
           run SetStation by double-clicking on its icon; a window appears prompting you for
           the new station number. If you decide you do not wish to change the station
           number. press the Esc key. For full details of the SetStation command. see page 53.




                                                                                                37
38
       4              Troubleshooting


                         his chapter list s t he various error and warn ing messages that you may get from
- -.                  T  the AUN software, and gives further informat ion o n what may cause each
                      message. Th is will help you to isolate the cause of any problems.
                      It also gives you hints on what you ca n do to establ ish the ca use of any problems
                      you have in communicating between different networks.

                      Finally it gives a warning for more advanced users who may wish to rei nitia lise any
                      of the AUN modu les.


       Warnings and error messages
                      This sect ion details t he warnings and error messages that you may get at AUN
                      start-u p time. These differ for cl ient stations an d gateway stati ons.

               Client stations
                      Client stations present any problems as wa rn ings, thus:

                      Warning: Please set a station number in the range 2 to 254

                      The con figured station number of t he cl ient station is not in t he range 2 - 254.

                      Warning: Possible net hardware problem; check device support module

                      The cl ient station cannot access the network interface specified in Net$Device.
                      (The network interface it specifies is not present. or is fa ulty; alternati vely the driver
                      mod ule for th e interface is m issi ng, o r has not correctly loaded and in it ialised.)

                      Warning: No AUN MAP data; possible Gateway configuration error
                      Warning: No AUN Routing data; possible Gateway configuration error

                      The cl ient stati on started its initialisatio n exchange with a gateway station, but did
                      not complete it. The warn ing te lls you which data t he cl ient station failed to
                      receive ; the usual reason for this is that t he informati on in the Map and/or
                      Configure files is not correctly configured on the gateway station .

                     Warning: No access to network; restart computer to clear

                     The Internet module (a part of the AUN software ) is not respondi ng.




                                                                                                              39
Warnings and error messages




           Gateway stations
                    Gateway stations present any problems as errors. refusing to start until the
                    problem is so lved. Possible errors are:

                    Interface card or driver not present

                   The gateway station cannot access the network interface specified in Net$Device or
                   Net$DeviceB. (The network interface it specifies is not present. or is faulty;
                   alternatively the driver module for the interface is missing, or has not correctly
                                                                                                        .,_
                   loaded and in itialised.)

                    Cannot open MAP

                   The gateway station cannot find its MAP file .

                    Net number out of range in MAP

                    A net number specified in the Map file is not in the valid range I - 252.

                    Non~Econet net number < 128 in MAP

                    A net number assigned in the Map fi le to a non-Econet network is not in the
                    permitted range 128 - 252.

                    Cannot open Configure
                   The gateway station cannot find its Configure file.

                    Invalid slot number in Configure
                    A slot number given in t he Configure file is not in the valid range 0 - 3.

                    Wrong number of interfaces in Configure
                   The Con figure file does not describe exactly two network interfaces .

                    Unknown network name in Configure

                    A network name used in the Configure file does not also appear in the Map file.

                    Duplicate Econet in Configure

                   The Configure fi le describes more than one Econet interface.

                    Duplicate slot number in Configure

                   There is more than one network interface assigned to a given slot number in the
                   Configure file .




40
                                                                                      Troubleshooting




Problems communicating between different networks
              If you have problems communicating between different networks. you should first
              check that all the necessary hardware and software is runn ing. If it is, t hen the
              problem may be caused by a mistake in a gateway station's Configure file . In
              particular. if your network has any gateway stations with two interfaces of the same
              type (e.g. Ethernet). these may be connected the wrong way round (i.e. the two
              networks may be physically connected the opposite way to that specified in the
              Configure fi le) .
              If you suspect that th is may have happened you should type
               *NetStat a

              on a selection of client stations. If a cl ient station has detected that there may be a
              problem you will see one of the warning messages described earlier:
              Warning No AUN MAP data ; possible Gateway configuration error
              Warning No AUN Routing data ; possible Gateway configuration error


Reinitialising the AUN modules
              The main AUN software is made up from fou r modules:
              e    Net
              •    Internet
              •   a device driver module (such as EconetA)
              •    Econet - which is only active if there's an Econet interface fitted.

              Sho uld you ever have cause to use t he *RMRelni t comma nd to re init ialise the
              Internet. device driver or Econet module, you must subsequently reinitialise the
              Net module if you are to restore the AUN system as a who le.




                                                                                                  41
42
5   Commands


        his chapter gives details of the * Commands provided by the AUN software.
    T   These commands may help you in managing your network, and seeing how it is
    operating. To use the more esoteric commands you will need a more technical
    understanding of AUN than we have so far given you , particularly its use of Internet
    addressing. You'll find this information in the chapter entitled Technical information
    on page 55 .
    The list below summarises the commands in this chapter:

        Command                 Summary                                          Page
        *Configure BootNet      Sets the configured state for whether or not     44
                                the AUN software is loaded from ROM
        * Eclnfo                Displays Econet driver module internal           45
                                statistics
        *El Info                Displays Acorn Ethernet II driver module         45
                                internal statistics
        *E21nfo                 Displays Acorn Ethernet I driver module          45
                                internal statistics
        *lnetlnfo               Displays Internet module internal statistics     46
        *NetMap                 Displays the current AUN map tab le              47
        *Net Probe              Reports if a remote station is accessible        48
                                and active
        * NetStat               Displays the current status of any network       49
                                interface(s) configured for AUN
        * NetTraceOff           Turns off a gateway's tracing of routing         50
                                protocol messages
        * NetTraceOn            Turns on a gateway's tracing of routing          51
                                protocol messages
        *Networks               Displays the current AUN routing table           52
        *SetStation             Sets a station 's number                         53




                                                                                      43
* Commands




*Commands
                                                                           *Configure BootNet
                   Sets the configu red state for whether or not the AUN software is loaded from ROM

             Syntax
                      *Configure BootNet OnlOff                                                              -
             Use
                      *Configure BootNet sets the configured state for whether or not the AUN software
                      is to be loaded from ROM. Drivers are always loaded from the ROM, irrespective of
                      this configured setting. This command is only available on stations fitted with
                      an AUN client ROM .

                      For such stations. you should configure this value to 'On' if the station is to be a
                      client station using an AUN-configured network, and to 'Off' otherwise (i.e. if the
                      station is to be a gateway station, or to be connected to a TCP/IP-configured
                      network) .

                      The default state at insta llation of t he ca rd is 'Off'.

             Example
                      *Configure BootNet On

             Related commands
                      None




44
                                                                                    Commands




                                                                         * Devicelnfo
         Displays driver module internal statistics

Syntax
         *Ee Info
         *El Info
         *E2Info

Use
      A *Devicelnfo command displays detailed information about driver module activity.
      Each of t he standard Acorn drivers provides such a command:
             Command           driver for:
             *Eclnfo           Econ et
             *E l Info         Acorn Ethernet I
             *E21nfo           Aco rn Ethernet 11

         We expect th ird party drivers to provide a correspond ing command; you should see
         the documentation supplied for the command name.
         It is presented mainly as an aid to troub le-shooting, should you requi re it.

Example
         *E2Info
         Card Info              Slot=l, Ethernet address=00:00 : a4 : 00 : 01 : 00

         I/0 Stats              Rxframes=ll3, Rxerrs=O , Txframes=lll, Txerrs=O
                                Collisions=O

Related commands
         None




                                                                                          45
*lnetlnfo




                                                                                           *lnetlnfo
                     Displays Internet module internal statistics

            Syntax
                     *Inetinfo

            Use
                     * lnetlnfo displays information and statistics about the current state of the Internet
                     module. which forms a part of the AUN software. Most of the information displayed
                     is runic in nature. It is presented mainly as an aid to trouble-shooting. shou ld you
                     require it.

            Example
                     *Inetinfo

            Related commands
                     None




46
                                                                                  Commands




                                                                            *NetMap
         Displays the current AUN map table

Syntax
         *NetMap [net_number]

Use
         *NetMap displays the current AUN map tab le either for the specified net. or for all
         nets if no parameter is specified. The map table shows the net number of each net.
         its name. and its Internet address.
      Each station obtains the information held in the map table from a gateway's Map
      file. Since this file is identical for all gateways on a correct ly set up network. the
      output from this command is the same for all stations. and only varies when the
      network's layout is altered.

Examples
         *NetMap 129
         129     science                   1.3 . 129 .x
         *NetMap
         1       compsciA                  1.1.l.x
         2       compsciA                  1.1.2 . x
         3       compsciA                  1.1.3 . x
         128     compsciB                  1.2.128.x
         129     science                   1.3.129.x
         8       art                       1.4 . 8 . x
         130     business                  1 . 5 . 130 . x
         131     backbone                  1.6.131 . x

Related commands
         *Networks




                                                                                          47
*NetProbe




                                                                                    *NetProbe
                     Reports if a remote station is accessible an d active

            Syntax
                     *NetProbe net_number.station_number

            Parameters
                     net_number                remote station's net number
                     station_number            remote station's station number

            Use
                     *Net Probe reports if a remote station is accessible and active. and hence can be
                     reached from t he local station and network. This command does so by sending a
                     control message t o t he specified statio n and awaiting a reply.

            Examples
                     *NetProbe 128.135
                     Station present
                     *NetProbe 128.201
                     Station not present

            Related commands
                     None




48
                                                                                                            Commands




                                                                                                          *NetStat
             Displays the current status of any network interface(s) configured for AUN

    Syntax
             *NetStat [a ]
,
    Parameters
             a          give all information. rather than simplified version

    Use
          *NetStat displays the current status of any network interface(s) configured for
          AUN. The optiona l parameter a gives extra information, includ ing traffic counters
          and full IP addresses. Known network numbers which are marked with an asterisk
          ('* ')represent nets in a d irectly connected Econet network.

    Example
             *NetStat a
             Native Econet         0 . 19                         information fo r nalive Econet

          Interface               EconetA                         information fo r first AUN interface
          AUN Station             8 . 19
          Full address            1.4 . 8 . 19

          Interface                ELher2                         informalion fo r second AUN interface
          AUN Station              131 . 19
          Full address             1.6 . 131.19

             Known nets            1        2       3      *8        128       129        130
                                   131
                                                           informalion below only given if optional parameter a supplied
          TX stats                 Data=O , Immediate=2 , Imm_Reply 0 , ReLry=O
                                   Error=20 , Data_Ack=S , DaLa_ Rej=O , BroadcasL= l O
                                   (local=O, global=5)

             RX stats              DaLa=S, Immediate=O , Broadcast=O, Discard=O
                                   Retry=O, Error=O , Data_Ack=O, Data_Rej=O
                                   Imm_Reply=2, Reply_ Rej=O

             Module status         0140


    Related commands
             None




                                                                                                                     49
*NetTraceOff




                                                                                     *NetTraceOff
                        Turns off a gateway's tracing of routing protocol messages

               Syntax
                        *NetTraceOff
                                                                                                          .-.
               Use
                        * NetTraceOff turns off a gateway's generation of trace information about its
                        t ransmission and reception of routing protocol messages. For more details, see
                        the description of the * NetTraceOn command.
                        This command is provided by the gateway variant of the AUN module, and is hence
                        only available on gateway stations. It is anyway irrelevant to client stations.

               Example
                        *NetTraceOf f

               Related commands
                        * NetTraceOn




50
                                                                                        Commands




                                                                         *NetTraceOn
         Tu rn s o n a gateway's tracing of routing protocol messages

Syntax
         *NetTraceOn [filename]

Parameters
         filename                    name of fi le to which to direct o utput

Use
         * NetTraceOn turns o n a gateway's generation of t race information about its
         transmissio n and reception of routing protocol messages. Th is informat ion is
         sto red in the given fi le, or - if none is specified - in the file !Gateway.Trace. You can
         load t he trace fi le into a text editor such as Edit in the usual way.

      To view t he default file you will need to open t he Gateway application directory;
      hold down the Shift key whi le you double-click on its icon.
      This command is provided by t he gateway varia nt of t he AUN modu le, and is hence
      only available on gateway stations. It is anyway irrelevant to client stations.

Example
         *NetTraceOn

Example output
      Fri Mar 27 16:26 : 06: ==> 131.123
          compsciB            local
          backbone            local
      Fri Mar 27 16 : 26 : 17: ==> 131.19
          compsciB            local
          backbone            local
      Fri Mar 27 16 : 27:31: ==> 131.150
          compsciB            local
          art                 gateway=l
          backbone            local

Related commands
         * NetTraceOff



                                                                                                51
*Networks




                                                                                        *Networks
                     Displays the current AUN routing table

            Syntax
                     *Netwo r ks

            Use
                     *Networks displays the current AUN routing table. This shows the names of any
                     local networks (i.e. those to which the station is directly connected). It also shows
                     the names of those remote networks that the station knows how to reach. and the
                     gateway that it will use to do so

                  The AUN routing table alters as gateways start up and shut down. and so the
                  information returned by this command varies as the state of the network alters.

            Examples
                  *Networks                                                    a client on the 'backbone' net
                  a rt                      g a teway= 131 . 19                connected to the 'art' net by
                  backbone                  l oca l                            gateway 131.l9
                  *Networks                                                    a gateway between the 'art'
                  ar t                      local                              net and the 'backbone' net
                  backbon e                 l oca l                            (i.e. station l 3 l. l 9 above)

            Related commands
                     *NetMap




52
                                                                                Commands




                                                                     *SetStation
      Sets a station 's number

Syntax
         *SetStation [station_number]

Parameters
         station_number          a station number in the range 2 - 254

Use
      *SetStation sets a station's number. storing it in CMOS RAM so it is not lost when
      the computer is switched off. If no number is specified then one is prompted for. If
      the new station number given is invalid, then the curren t station number is
      preserved.
      This command is not a part of the standard AUN software, to prevent users from
      altering station numbers. It is instead supplied as a separate program on the
      Support disc of the Level 4 FileServer distribution, in the ArthurLib directory. You
      can run this program from the desktop by double-clicking on its icon; a window
      shows the prompt for the station number.
      The number is sto red in the same location as is used by Econet to store station
      numbers. If the station is connected to both an AUN network and a native Econet.
      it will accordingly use the same station number for both types of network. Altering
      the station number for one network will alter it for the other.
      You can find o ut a station's current station number by typing at a command line:
         *Help Station           if Econet is fitted
         or:
         *Net Stat               if AUN is installed

Examples
         *SetStation 20
      *SetStation
      New station number: 20

Related commands
         *Help Station


                                                                                       53
54
6           Technical information


                his chapter gives some more technical information on how the AUN software
            T   works. You don't need to read this chapter, since you can install , use and
            manage the network without knowing any of the information it conta ins. However,
            the more technically minded amongst you IT'ay be interested in what follows .


Protocols
            AUN uses the UDP. IP. ARP, RevARP and RIP protocols from the TCP/IP family:
            •   The transport protocol is User Datagram Protocol (UDP). enhanced by a
                proprietary handshake mechanism designed to support the semantics of
                Econet SWI ca ll s. This is not a straightforward port o f the four-way handshake
                mechanism used by native Econet, but is rather a two-way handshake protocol
                overlaid with a timeout and retransmission mechanism better suited to the
                characteristics of IP traffic.
                TCP itself is not used, as it is a stream oriented protocol unsuited to
                supporti ng an Econet-like data delivery service.
            •   The network protocol is Internet Protocol (IP)
            •   Address Resolution Protocol (ARP) is used to map IP addresses into physical
                network addresses.
            •   Reverse Address Resolution Protocol (RevARP) is used by client stations to
                request their own IP addresses from gateway stations.
            •   Routing Information Protocol (RIP) is used to pass routing table information
                between stations.


Software
            The AUN software consists of three closely related modules:
            •   The Net module implements the two-way acknowledgement handshake, and
                presents an Econet-like service to applications via Econet SWI calls. It also
                implements the RIP function.
            •   The Internet module implements UDP, IP, ARP and RevARP protocols. and
                exports an industry standard (Berkeley socket) interface to other RISC OS
                software such as the TCP/IP Protocol Suite.




                                                                                              55
Software




                 •    The device driver module enables the AUN software to communicate with a
                      particular network interface. Each type of network interface needs its own
                      device driver.
                      The AUN software comes with three different driver modules: EconetA (for
                      Econet interfaces). Ether I (for an Acorn Ethernet l card). and Ether2 (for an
                      Acorn Ethernet II card). The Econet driver accesses the network interface via
                      the Econet handler resident in the RISC OS ROM , whereas the Ethernet drivers
                      directly access the Ethernet hardware.
                                                                                                                                                               "
           The software in detail
                 The following diagram illustrates the relationship between the modules in AUN:
                                                                   .-------·-
                                                                                      Application
                                                                                      e.g. NetFS                                                NFSFiler   I
                                                                                                           Econet                     TCP/IP
                                                                                                           SW/                       Protocol
                                                                                                           interface                    Suite


                                                                                                     Net                                         NFS
                        !~-············-·-~-·~

                                                                                                                        Internet
                        I         Econ et    :
                                                                                                                         socket
                        i   (in RISC OS ROM) i
                                                                                                                       interface :
                        I
                        >. ••••••••••••   ······················r······································'


                                                                                                                       Internet
                                                   Econ et

                                                                                                                            Driver
                                                                                                                            Control
                                                                                                                            interface

                                                                                                                 Network driver
                                                                                                                 e.g. Ethernet



                                                                                                                       Network


                  There is a particularly close connection between the Net module and the Econet
                  module. The Net module learns which nets may be accessed via a directly
                  connected Econet. and which nets need to be accessed via IP (ie nets that do not
                  use Econet, or nets using Econet that can only be reached via a gateway) . The Net
                  module intercepts SWI calls t o Econet from higher-level applications such as




56
                                                                               Technical information




             NetFS, NetPrint and Broadcast Loader. and - by examining the destination net
             number - determines whether to route the calls to the Econet module for traffic
             over native Econet. or to the Internet module for traffic over IP.
             If the AUN station does not have an Econet interface fitted then the Econet
             software module will not be present, and so all traffic will be via the Internet
             module and IP protocol.

             The Internet socket interface - used by the Net module in AUN - remains exposed
             for parallel use by other applications. Hence other protocols running over IP, such
             as NFS. can run at the same time as AUN.


Addresses in Econet and AUN
             Under native Econet. users and programs uniquely identify each station with two
             one-byte numbers. thus:
                 net.station
             Under AUN, users and programs use exactly the same scheme. to preserve
             compatibility with native Econet. However, the underlying Internet protocols used
             by AUN use four-byte numbers to identify stations. The AUN software therefore
             needs to trans late each two-byte address passed by a user or program into a
             four-byte IP address. The AUN interpretation of each of the four bytes is:
                 site. network. net.station
             The bottom two bytes (net.station) are the same two bytes as are seen by users and
             programs. The network byte is used to provide additional routing information to the
             underlying IP software only, so that it can route data to the correct destination
             network. The site byte is currently unused and always has a value of one.
             Technically speaking, an AUN IP address is a Class A IP address. with a netmask of
             &FFFFOOOO.
             For example. the AUN interpretation of a command - in the normal IP emphasis -
             to:
                 'send data to host I .3.129.16'
             is actually:
                 'send data to station 129. 16 ...    (which is located in network number 3)'
             or. more meaningfully:
                 'send data to station 129. I 6 ...   (which is located in the science network)'.




                                                                                                57
AUN IP address configuration




                     The difference between the addressing used by native Econet and the IP address
                     used by AUN is summarised by the table below:


                               Network           Bytes                Form             Examples

                                                                                       3.2
                       Native Econet address       2                net.station        8.103
                                                                                       129.12

                                                                                       1.1.3.2
                          AUN IP address           4           1.network.net.station   1.4.8.103
                                                                                       1.3.129.12



AUN IP address configuration

            How a gateway station finds its full IP address
                     When a gateway stati on starts up. it reads its station number from CMOS RAM .
                     (Th is number is set by the SetStation comma nd; see page 53 )
                     To find the site, network and net numbers of both its interfaces. the gateway
                     station looks at its Map file and its Configure file

                     The Map file

                     The Map file tells the gateway station the IP address of each net on the site. As an
                     example, let's look at the Map file for the site illustrated on page 18:
                     I Example : Large site network containing 5 dept networks linked via backbone

                     compsciA            1 2 3                    old compblock econet
                     compsciB            128                      compblock Ethernet
                     science             129                      science Ethernet
                     art                 4                        art room econet
                     business            130                      business studies ethernet
                     backbone            131                    I backbone ethernet

                     The gateway station converts each network name to a network number in the order
                     they're read; the first network has the number l , the second is number 2, and so
                     on. Adding in the net numbers to the example above, the follow ing full IP




58
                                                                    Technical information




addresses apply to the example network. (The site number defaults to I , and the
station fi eld is read by each indi vidual station from its con figured value in CMOS
RAM) .


    Network           Network              Net                 Returned
     name             number             number               IP address

                                            1                 1.1.1.station
    compsciA              1                 2                 1.1.2.station
                                            3                 1.1 .3.station

    compsciB              2                128               1.2.1 28.station

     science              3                129               1.3.129.station

          art             4                 4                 1.4.4.station

     business             5                130               1.5.130.station

    backbone              6                131               1.6.131 .station


The Configure file

The Configure file tells the gateway station its own position in the site: specifically,
which network is connected to which interface. For example:
I Examplel :
       network compsciA is Econet ;
       network backbone is Ethernet .

Econet            is compsciA
Slot; 0           is backbone

This tells the gateway that its Econet interface is connected to the compsciA
network. and its Ethernet interface (in slot 0) is connected to the backbone
network. What it does not tell the gateway is whether the Econet interface is
connected to net I , 2 or 3. The gateway station resolves this by reading the correct
net number (in this case 2) from an Econet bridge on its own net. Thus. if the
station number were 7, the two interfaces' IP addresses would be:
     1. 1.2.7         for the Econet interface
     1.6. 131.7       for the Ethernet interface
Note that an Ethernet network must always consist of a single net, and so the
gateway does not have to resolve the same ambiguities as for Econet.




                                                                                     59
AUN IP address configuration




            How a client station finds its full IP address
                     Like a gateway station, an AUN client station reads its station number from CMOS
                     RAM at start-up time.
                     However, at t his stage it does not know its site, network and net numbers; instead.
                     it finds these out from a gateway station connected to its local network.

                     To do so the client station broadcasts a RevARP message requesting its IP address.
                     The gateway receives this broadcast on the interface that is connected to the
                     client's network. and returns that interface's IP add ress, first setting the station
                     number to zero:
                         site. network. net. 0
                     Because the gateway station's interface and the client station are on the same
                     network, the returned site and network numbers are the refore the same as those of
                     the client station. The net numbers will also be the same, unless the client station
                     and the gateway station are on different nets within the same network (which can
                     only be the case if they are separated by Econet bridges).
                     The cl ient station takes the returned address and substitutes its own station
                     number. It also determines if it is connected to a bridged Econet; if so, it replaces
                     the returned net number - which may be incorrect - with the correct net number,
                     read from an Econet bridge on its own net

            Default addresses
                     If a client station does not get a response to its request for its full IP address, th is
                     means that no gateway computer is present and so the local network is isolated.
                     This being the case. then:
                     •   If the station is connected to an Econet it will use native Econet rather than
                         the Internet protocols used by AUN.
                     •   If the station is connected to any other network it adopts a default IP address
                         of I 0 I 28.station, giving a user address of I 28.station.
                     When/if a gateway computer subsequently comes 'on-line' it will immediately send
                     a message to the other stations on the previously isolated network. so they may
                     then complete the ir address and routing configuration, and get access to all other
                     networks in the AUN system.
                     Consequently whi le a network is isolated all its stations may commun icate
                     between themselves; stations don't 'hang' awaiting a response from a gateway. You
                     may later start up a gateway station to bring the isolated network into your site's
                     AUN network. However, since this is likely to change 'on the fly' all the addresses of
                     that network's stations, you must take care only to do this when there are no users
                     active on the network.


60
                                                                                  Technical information




Application program interface
              The application program interface, or AP!, is the same as the RISC OS 3 (version
              3. I 0) Eco net SWI interface, with certa in usage qualifications described below. For
              full details. refer to the RISC OS 3 Programmer's Reference Manual.
              Existing user appl ications which access Econet do not require functiona l
              modification at the network interface in order to run over an AUN network.
              The AUN module intercepts SWI calls to Econet from user software. It treats the
              ca lls differently according to how it can access the destination station:
              •   If th e destination station can be accessed directly via Econet, AUN passes the
                  SWI calls to the resident Econet handler. Th is avoids unnecessary IP protocol
                  overheads for a localised Econet-only transaction.
              •   Otherwise the destination station must be accessed via IP. AUN maps the SW!
                  ca lls into calls to the Internet module, having first expanded the two-byte
                  net.station destination address into a four-byte site.network.net.station IP address.
              The maximum amount of data which can be passed in a single transmission SW!
              via IP is 8192 bytes.
              When t ransmitting to a station via IP. transmission SW! cal ls wil l return on ly the
              error values Status_NetError and Status_NotListen ing in the event of fai lure. Over
              raw Econet other Econet-specific error values may be returned.

        Constraints on the use of Econet SWI calls over AUN

              Immediate operations
              In general the Immediate mechanism is considered to be Econet speci fic. The only
              Immediate operation supported by AUN over IP is Econet_MachinePeek. All other
              Immediate SW! ca lls return Status_NotListening, unless the destination station is
              accessible via a directly connected Econet.

              Transmission strategy
              An application's choice of va lues for the Count and Delay parameters it passes to
              transmission SW!s may make assumptions about the actual physical
              characteristics of Econet. For example some Econet utility programs set the Cou nt
              to 0 in Immediate operations. relying on the fact that the return of a scout
              acknowledge frame in response to a va lid scout frame wil l always be effectively
              instantaneous. However. over an AUN IP network this assumption is invalid; the
              functional equiva lent of the scout acknowledge may arrive 'sometime' , or even
              'never'.




                                                                                                   61
Application program interface




                      Consequently AUN uses a retransmission strategy more suitable to the nature of IP
                      traffic, whilst retain ing the existing retransmiss ion strategy for transmissions to a
                      directly connected Econet. The retransmission strategy for AUN over IP is as
                      follows :

                      For ordinary data, AUN employs a two-way handshake. A receiving station will
                      return a positive acknowledgement if it has successfully received a data frame into
                      an open receive block. or else a reject message if there is currently no open receive
                      block. or some other detectable reception error has occurred.

                      If Count> I
                          The maximum elapsed timeout period in seconds (Tl requested by the
                          application is computed as:
                          T = (Count x Delay) I I 00.
                          On receipt of reject messages. the sender will retransmit the data frame I 0
                          times after I centisecond timeouts, then :
                          If T < 5
                               T x 10 retransmissions wi ll occur. each after 10 centisecond timeouts;
                          Else
                                If the destination station is not on the same network as the sender
                                     exactly 50 ret ransmissions will occur. each after (T x I 00) I 50
                                     centisecond timeouts;
                                Else
                                    If the retry delay< 25 centiseconds
                                         exactly 50 retransmissions will occur;
                                    Else
                                        (T x 4) retransmissions will occur, each after a 25 centisecond
                                        timeout.
                                (Th is provides some optimisation for simultaneous loading of software
                                from a local file server. whi lst protecting against excessive overload at
                                gateway stations caused by rapid retransmission.)
                          If no response is received at all then:
                               If T < 5
                                    I retransmission will occur, after a 5 second timeout;
                                Else
                                    TI 5 retransmissions wi ll occur. each after 5 second timeouts.
                      Else
                          The sender will transmit exactly once. The transmission status will not change
                          until a positive acknowledgement o r a reject message has been received , o r a 5
                          second timeout has elapsed.


62
                                                                   Technical information




For an Immediate operation (i.e. Econet_Mach inePeek). a SW! ca ll with
Count= 0 or Count= l always results in a Status_NotListen ing return; no actual
net work tra nsmission is made. In other cases the sender transm its an Immed iate
message exactly o nce. changing transm ission status only when a response has
been received or a 5 second ti meout has elapsed.

Bridge protocol
Use of the Econet Bridge protocol by a RISC OS net utilit y program to ident ify va lid
net numbers does not work over non-Econet networks with in an AUN system. as
no actual Econet bridges are present to respond. However. cycling t hro ugh the
range of net numbers in a sequence of ca lls to Econet_ReadTransportType ca n
provide th is information without involving any network tra nsactions; the call
returns R2 = 0 if the given net number is not curren t ly accessible from t he local
station.
Note t hat this constra int does not affect use of the Bridge protocol o nto a di rectly
connected Econet syst em.

Meaning of net 0

In AUN. a statio n may be connected to both an Econet and an Ethernet at the same
time. This means that the assumption that Net 0 means the local network is no
longer safe. as the AUN so~ware co uld not. in this case. distinguish the two
connected networks with certai nty. Hence applications run ning over AUN should
strive to supply an actua l net nu mber with every tra nsm ission SW! call.

You should not e t hat th e actua l net number of a connected Econet may in fact
be 0. if there are no bridges present; however the net number of an Ethernet in a
correctly configured AUN network can never be 0. so no clash wi ll occur. If a net
number of 0 is supplied to a tra nsm ission SWI . AUN maps it to the net number o f
a directly connected net. with Econet taking priority over Ethernet if both are
connected.

Local broadcasts

If a station is connected to both Econet and Ethernet. transmit SW! request s for a
local broadcast - as issued by Broadcast Loader- are di rected to t he Econet on ly.

Data delivery
As with Econet. AUN over IP ca nnot guarantee that a message apparently correctly
received and acknow ledged by a rece iving stat ion wi ll not be retransmitted if the
acknowledgement is lost in t ransit. Applications usi ng AUN should t herefore
ensure t hat they can detect whether a t ransmission has been repeated This is
usua lly done by addi ng a sequence number or bit to transmissions.




                                                                                    63
64
             Appendix: AUN and TCP/IP


                  his appendix describes two ways of using together the software in this product
             T    and the software in Acorn's full standard TCP/IP product, the TCP/IP Protocol
             Suite. This is only likely to be relevant to you if you wish to mix together on the
             same network both RISC OS stations (including Level 4 FileServers) and UNIX (or
             RISC iX) computers.
             The first description tells you how to connect AUN-configured stations to an
             existing TCP/IP network. such as a University's campus-wide Ethernet to which
             UNIX workstations are connected. Using this method you could. for instance.
             connect Level 4 FileServers or Spoolers to standard TCP/IP networks.
             The second description tells you how to run the industry standard NFS protocol
             over an AUN-configured network, such as might be found in a school. Using this
             method you could, for instance. connect NFS file servers (such as RISC iX
             computers) to AUN networks.
             In both the above cases you would then be able to access both Level 4 FileServers
             and NFS file servers from the same RISC OS station. You can view the files on the
             Level 4 FileServer in a directory display using the Net icon . just as usual ; likewise
             you can view the files on the NFS file server using the NFS Filer. You can treat the
             files in the same way as those on any RISC OS filing system: for instance. you can
             transfer files between the different servers just by dragging them from one
             directory display to the other.
             The TCP/ IP Protocol Suite is available from your Acorn Network Dealer.


The Broadcast Loader
             The Broadcast Loader and the TCP/IP Protocol Suite are incompatible. and you
             must not use them together. In RISC OS 3 the Broadcast Loader is enabled by
             default. To disable it use the Configure application; see the RISC OS 3 User Guide for
             further details.




                                                                                                 65
Adding AUN-configured stations to an existing TCP/IP network




Adding AUN-configured stations to an existing TCP/IP network
                     Because both TCP/ IP protocols and AUN protocols are founded upon the same
                     Internet family of protocols. you can use both over the same physical network. The
                     software components you 'll need are:
                     •    !Internet        from the TCP/IP Protocol Suite
                     •    !BootNet         from AUN.
                     If you're setting the machine up as a Level 4 FileServer you'll also need:
                     •    !Server etc.     from the Level 4 FileServer.
                     Similarly, to set the machine up as a Spooler you'll also need:
                     •    !Spooler etc.    from the Level 4 FileServer.
                     The addressing scheme used must be consistent; both TCP/ IP and AUN must
                     number networks and stations in the same way.
                     The normal scheme used by AUN to map two-byte Econet addresses to four-byte IP
                     addresses only uses a very small subset of all possible IP addresses. (For full
                     details of this default mapping. see the chapter entitled Technical information on
                     page 55.) It's extremely unl ikely that this wil l match the addressing scheme already
                     used by your existing TCP/IP network. Consequently you'll need to install the AUN
                     software in a different manner to that you'd use on an AUN-configured network. so
                     that it uses the TCP/IP network's addressing scheme rather than its default one.

                     Don't use AUN client ROMS

                     You cannot use an AUN client ROM with a TCP/IP network. because the software it
                     contains assumes that the AUN addressing scheme is used. and so is only suitable
                     for an AUN-configured network. You must always load the software from disc.

                     Don't use AUN gateways

                     Likewise. AUN gateways assume that the underlying network uses the standard
                     AUN addressing scheme. which differs from the scheme used by a TCP/IP network.
                     Consequently gateways on a TCP/ IP network must be conventional TCP/IP
                     gateways. not AUN gateway stations (i.e. not stations running the AUN Gateway
                     application) .
                     You can set up a TCP/IP gateway between Econet and Ethernet using the TCP/IP
                     Protocol Suite. and hence connect AUN-configured Econet stations to an existing
                     TCP/IP Ethernet.




66
                                                                    Appendix: AUN and TCP/IP




Client installation
       Set up the Internet application

       Install the Internet application from the TCP/IP Protocol Sui te, configuri ng it to set
       up addresses that fol low the scheme used by you r existing TCP/IP network. You'll
       find full instructions for doing th is in the TCP/IP Protocol Suite Installation Guide.

       Set up the BootNet application

       The BootNet appl ication needs to set up explicit mappings between the two-byte
       net.station addresses used by Econet software, and four-byte addresses that are
       correct for your existing TCP/IPnetwork. This is done using the AddMaps file , held
       in the Files subdirectory. The format of the file is simple. It consists of a series of
       lines having the syntax:
       addmap bytel . byte2 . byte3 . 0 net

       where net is a net number used by RISC OS, and bytel, byte2 and byte3 are
       respectively the first. second and third bytes of the corresponding TCP/IP address.
       For example, the line:
       addmap 89 . 0 . 2 . 0 130

       would cause a RISC OS address of 130.station to be translated to a TCP/IP address of
       89.0 .2./ow_byte, and vice versa; so the RISC OS address 130.57 would correspond to
       the TCP/IP address 89.0.2.57.
       To set up these mappings:
            Load Edit onto the icon bar- if it's not already loaded.
       2    Open the BootNet appl ication directory by holding down the Shift key while
            you double-click on its icon .
       3    Open the Files subdi rectory of the BootNet application by double-clicking on
            its icon.
       4    Edit the AddMaps file:
            •    Load it into Edit by dragging its icon to the Edit icon on the icon bar.
            •    Edit it so that it specifies the mappings for your site.
            •    Save the edited AddMaps file, overwriting the original.
       No further configuration is necessary, as the Internet application specifies the
       network interface to use, and the address of the station.




                                                                                            67
Adding NFS file servers to an existing AUN network




             Loading the software
                     The procedure to load the software is almost iden tica l to that for a dedicated
                     AUN-con figured network- as described in the section entitled Loading tfte software
                     on page 36. Follow those instructions. with these two important changes:

                     Run the Internet application from the desktop boot file

                     You r desktop boot file must run the Internet appl ication before it runs the
                     BootNet application . For example:
                     Run $ . TCP_IP.!Internet
                     Run $ . ! BootNet

                     Do not set the station's number

                     You sho uld not use the SetStation program to set the station number. because that
                     is set in the Internet application 's !Configure file. Ignore the instructions in the
                     section entitled Set tfte station's number on page 23.


Adding NFS file servers to an existing AUN network
                     Just as you can add AUN -configured stations to a network set up for TCP/IP. so you
                     can do t he reverse . For example you might wish to add an NFS file server to an
                     existing AUN network. The softwa re components you' ll need to run o n a client
                     station to access an NFS file server on an AUN network are:
                     •    !Boot Net        from AUN
                     •    !NFSFiler        from the TCP/IP Protocol Suite.
                     Again the addressing must be cons istent; in t his case the NFS file server's IP
                     address must use the same site and network numbers as the AUN client stations
                     connected to the same network. (The addressing scheme·used by AUN stations is
                     described in deta il in the chapter entitled Technical information on page 55.) For
                     example. the compsciB network of our exa mple AUN site (illustrated on page 18)
                     has a site number of I, a network number o f 2, and a net number of 128. The
                     configured IP address of an NFS file server connected to this network must
                     therefore be 1.2. 128.byte. (For exa mple. you could use 1.2. 128.4.)

                     You should not start the NFSFiler application until after you have loaded the AUN
                     software at boot time. Full informatio n about using the NFSFiler to access fi les on
                     remote file servers is given in the TCP/IP Protocol Suite User Guide.




68
Glossary


T nisthoseglossar!J defines an!J new terms tnat !JOU ma!J have come across in tnis Guide - mostl!J
             tnat are tnat are specific to networking and to
                                                          AUN.    Terms in italics nave their own
definition in tnis glossar!J.
AUN -   Acorn Universal Networking, Acorn's new networking strategy, of which
this product is the core.

backbone network- a network the purpose of which is to carry traffic directly from
one network on a site to another.
boot file - a fi le used to load other software whe n a particular event occu rs, such
as switching on a compute r or logging on to a file server.
BootNet application - one of the two applications in the soft ware, which loads
the va rio us modules required for a client station to use AUN.

bridge - a hardware device used to link together two parts of a physical network
of t he same type (e.g. Econet) and to filter out data not destined for either pa rt.
Broadcast Loader- an Acorn product that enables the simultaneous transfer o f
identical data to a large number of clients from a single station.
Cheapernet- an alternative name for tnin Etnernet.
client station - a station connected to a single AUN-configu red net.
clock box - a piece of hardware used to supply a clock signal to an Econet.
desktop boot file - a boot file used when entering the RISC OS desktop.
driver- a module that connects the rest of the AUN software to a particula r type
of network interface.
Econet-Acorn's own low cost networking system.
Ethernet - an industry standard networking system offering a greater bandwidth
than Econet, but at a higher cost.
file server- a station on which other stations can store and retrieve fi les.
Gateway application - one of th e two applications in the software. which loads
the va ri ous modules required for a gatewa!J station to use AUN.
gateway station- a station connected to two AUN-configured networks , and used to
pass data between them.


                                                                                                 69
Glossary




           hub box - a piece of Ethernet hardware used to connect together twisted-pair
           Ethernet cabling from a number of stations.
           Internet- a family of protocols that have become an industry standard.

           Internet application - an application used only with TCP/IP configured networks.
           containing the necessary configuration files for AUN to work over such a network.
           IP- an abbreviation for the industry standard Internet protocol.

           Level 4 FileServer -Acorn software that turns an ordinary station into a file server
           without the need for specialised hardware.
           multiport repeater- a repeater that provides a number of identical outputs.

           native Econet- an Econet that uses ordinary Econ et protocols rather than AUN.
           net- a part of a network that appears to the user as a single entity.

           network- a physical network of a single type, delimited by any gateway stations
           used to connect it to other networks.
           network interface - a hardware device used to connect a computer to a network,
           typically produced as a plug in circuit board or as an expansion card.
           NFS-the Network File System. provided as a part of the TCP/IP Protocol Suite, used
           to access files on other machines running NFS (such as UNIX workstations).
           print server- a station to which other stations can send output for printing.
           protocol -    the way in which data is sent over a network.
           repeater - a hardware device used to extend the distance a network can cover by
           restoring the strength and quality of signals.
           riser - a vertical section of cabling used to connect networks on separate floors.
           and typically connected to them by bridges or repeaters .
           site -   a term for all the physical networks on a single AUN site.
           Spooler-Acorn software that turns an ordinary station into a print server without
           the need for specialised hardware.

           station -    a computer connected to a net.
           TCP/IP - an abbreviation for Transmission Control Protocol I Internet Protocol.
           an industry standard used in particular by UNIX computers.
           TCP/IP Protocol Suite - an Acorn product providing a wide range of facilities to
           RISC OS stations connected to a TCP/IP configured network.




70
                                                                           Glossary




thick Ethernet- a variety of Ethernet cabling able to support more stations over a
lo nger cable run t han thin Ethernet, but in a less conven ient and more expensive
form.
thin Ethernet - a variety of Ethernet cabling able to support fewer stations over a
shorter cable run than thick Ethernet. but in a more conven ient and less expensive
form.
twisted~pair Ethernet- a variety of Ethernet cabling that is inexpensive. and used
to connect a single station to a hub box.
UNIX -   a widely used operating system.




                                                                                71
72
Index


                                                   bus network see network (bus)
A
Address Resolution Protocol see ARP
addressing see IP address. net (number) and
        station (number)                           c
API 61-63                                          cabling 13
application program interface see API              CAD 14
ArmBoot application 23-24                          Cheapernet see Ethernet (thin)
    PreDesktop file 24                             client station 44
ARP 55                                                 definition 4, 69
AUN                                                     installation 22, 23-24, 26-28
    client ROM 5, 22, 44, 66                            installation for TCP/IP .67
    definition I, 69                               clock box 69
    installation 21-37                             coaxial cable see cabling
    installation for TCP/IP 65-68                  configuration see station (configuration)
    introduction I                                 *Configure BootNet 22. 37. 44
    loading 22. 23-24, 36-37, 44, 68
    program interface see API
    software 5
    user interface see user interface
                                                   D
                                                   data delivery 63
                                                   data transfer rate 9-10
                                                   desktop boot fi le 36-37, 68, 69
8                                                  device
backbone network see network (backbone)                 reinitialising 41
BBC computer 6                                     * Devicelnfo 45
boot file 69                                       distribution disc 25
    see also desktop boot file                     driver 12, 27, 34, 39, 40. 45 , 56, 69
Boot user 23                                       DTP 14
BootNet application 5, 26-27, 36, 67, 68, 69
    AddMaps file 67
    !Configure file 27
    Drivers subdirectory 27
                                                   E
bridge protocol 63                                 *El Info 45
bridge see Econet (bridge) and Ethernet (bridge)   *E21nfo 45
Broadcast Loader 7-8. 57, 65, 69                   *Eclnfo 45
buffering 32



                                                                                               73
Index




Econet I , 3. 9-11. 13. 61, 66, 69. 70
    bridge 3. 59, 60. 69
                                         G
    cost 11                              Gateway applicat ion 5. 28-34, 36, 69
    limitations I 0                          !Configure fi le 34
    native 6                                 Configu re file 30-32. 39, 40. 59
Econet module                                Drivers subdi rectory 34
    reinitialising 41                        Map file 28-30, 39, 40. 58-59
Econet_ReadTransportl'ype 63                 memory usage 32-33
EconetA see driver                           Trace file 51
error messages 39-40                     gateway station 6, 14-15. 44, 51, 66
Ether! see driver                            definition 4, 69
Ether2 see driver                            installation 28-34
Ethernet I , 3. 9-12. 13. 66. 69             number 5
    bridge 3. 15, 69
    cost 12
    interfaces 12
    limitations 11
                                         H
    repeater 13. 15. 70                  *Help Station 53
    ri ser 13, 15, 70                    hub box I I . 70
    thick 11-12, 13. 71
    thin 11-12. 13. 71
    twisted-pair 11-12. 7 1
example network see network (example)
                                         im mediate operations 61
expa nsion ca rd
                                         *lnet lnfo 46
    slot number 30-3 1.40
                                         interface see API and user interface
                                         Internet application 66, 67, 68, 70
                                              !Configure fi le 68
F                                        Internet modu le 39. 55
file server 4, 14, 23. 69                     rein itialising 41
      using 2                            Internet Protocol see IP
     see also Level 4 Fi leServer        IP 55, 70
FileStore 6                              IP address 49, 55, 57-60. 66. 68
                                              default 60



                                         L
                                         Level 3 Fi leServer 6
                                         Level 4 FileServer 23-24. 32-33. 37, 65. 66
                                         Level 4 FlleServer 6. 35, 70
                                         loading see AUN (loading)
                                         local broadcasts 63
                                         logging on 37


74
                                                                                           Index




                                                 numbering see net (number) and st ation
M                                                       (numbe r)
map table 47
   see also Gateway application (Map file)
Master computer 6
master discs 25-26                               0
memory usage 6, 14                               Open Systems
   see also Gateway application (memory usage)

                                                 p
N                                                print serve r 4, 14, 70
net                                                  using 2
    definition 3, 70                             program interface see AP!
    number 2, 3, 28. 40. 57-60                   protocol 70
     128 3, 60
    zero 3, 63
Net module 55
    reinitialising 41
                                                 R
Net$Device 27. 34, 39, 40                        README file 5
NetSDeviceB 34. 40                               repeater see Ethernet (repeater)
NetFS module 57                                  RevARP 55, 60
*NetMap 47                                       Reverse Address Resolution Protocol see RevARP
netmask 57                                       RIP 55
Net$Memory 34                                    RISC OS
NetPrint module 57                                    version 5
* NetProbe 48                                    RISC OS
*NetStat 41,49,53                                     version 22
*NetTraceOff 50                                  riser see Ethernet (riser)
* NetTraceOn 51                                  ROM see AUN (client ROM)
network                                          Routing Information Protocol see RIP
    backbone 13, 69                              routing table 52
    bus 11
    definition 2. 70
    design 9-19
    example 15-19
                                                 s
    name 2, 28. 40. 58                           Server application 66
    number 57-60                                 *SetStation 22. 23. 37. 53, 58, 68
    star 11                                      site
*Networks 52                                          definition 70
NFS 57, 70                                            number 57-60
NFS file server 7, 65                            slot number see expansion card (slot number)
NFS Filer 65                                     software see AUN (softwa re)
                                                 Spooler 32-33. 35, 37, 65 , 66, 70


                                                                                                75
Index




star network see network (star)
station
     configuration 23, 37
     definition 4. 70
     hardware requirements 5-6, 14
     number 2, 4, 39, 53, 57-60
     see also client station and gateway station


T
TCP 55
TCP/IP I , 7, 44, 65-68. 70
TCP/IP Protocol Suite I. 7, 65-68, 70
thick Ethernet see Ethernet (thick)
thin Ethernet see Ethernet (thin)
trace information see Gateway Application (Trace
         file)
Transmission Control Protocol see TCP
transmission strategy 61-63
troubleshooting 39-41
twisted-pair Ethernet see Ethernet (twisted-pair)



u
UDP 55
UNIX 7. 65, 71
User Datagram Protocol see UDP
user interface 2



w
warning messages see error messages




76
                          Reader's Comment Form
                                              AUN Manager's Guide

We would greatly appreciate your comments about this Manual. which will be taken into account for the
next issue:

Did you find the information you wanted?




1

    Do you like the way the information is presented?




    General comments:




                                                           If there is not enough room for your comments, please continue overleaf

How would you classify your experience with computers?


              D
         FirsHime user
                                        D
                                Used computers before
                                                                          D
                                                                Experienced user
                                                                                                            D
                                                                                                      Programmer



Cut out (or p11otocopy) and post to:     Your name and address:
Dept RC. Technical Publications
Acorn Computers Limited
645 Newmarket Road
Cambridge CB5 8PB                        This information will only be used to get in touch with you in case we wish to explore your
England                                  comments further
AEO J2
