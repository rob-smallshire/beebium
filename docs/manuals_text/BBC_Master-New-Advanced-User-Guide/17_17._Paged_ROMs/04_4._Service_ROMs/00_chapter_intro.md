# 4. Service ROMs

OSHWM to HIMEM         main memory (boundaries variable)
&400 to &7FF           language workspace
&00 to &8F             language zero page workspace

These areas are reserved for use by languages running on non-Tube
machines and on 6502 second processors.

17.3.4 Language ROM compatibility
The first question that a programmer should consider before
implementing software in a Language type ROM is whether it actually
needs to be a language ROM? Many utilities are only required
transiently and it is better to implement them as service type ROMs. A
routine in a service type ROM can then be used from the language
environment.

The language should have a service entry point so that it may be
selected by a *command and be able to respond to changes in OSHWM.
It must be remembered however that a 6502 language ROM is copied
across to a 6502 second processor when the Tube is active. When
running on a second processor, service calls will not be received by the
language ROM. The service code should not use the language work
space (&400-&7FF or language zero page) because the service code is
executed in the i/o processor and has the equivalent status of the
current ‘language’. The language code should not attempt to perform
any manipulation of hardware by direct poking as this would make it
machine dependent. The programmer may wish to implement hardware
dependent routines in the service section of the ROM. The language
code should communicate with the service code using unknown
OSBYTE calls etc. for this purpose.

17.4 Service ROMs
Service ROMs contain code which is entered via the service entry point.
Service ROM code will always be executed in the ROM itself i.e. always
in the i/o processor c.f. language ROMs. The calls made by the
operating system to service ROMs are called paged ROM service calls
but will usually be referred to as just ‘service calls’.

The type of software which might be implemented in service type ROMs
are filing systems, user printer drivers, extension VDU commands and
languages; In fact just about anything. It should be noted that extreme
care should be taken to implement paged ROM service routines
correctly.

                                  294
