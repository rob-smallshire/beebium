# 17. Paged ROMs

17 Paged ROMs
The Acorn BBC microcomputers allow a number of ROM based
programs to be resident in a machine in the same address space. Each
ROM is selected (paged in) as required and then de-selected (paged out)
as software in another ROM is required. The B+ and Master series BBC
microcomputers contain additional RAM which may be used in the
same way as paged ROMs. This memory is described in chapter 12 and
the description of paged ROMs below is equally applicable to this
sideways RAM.

Paged ROMs work broadly in one of two ways. They act either as
languages such as BASIC and LISP or as utilities such as filing systems
and device drivers. Languages may also include such things as word
processors and CAD graphics packages.

At any one time only one language should be active. Thus most
machines will enter BASIC as the default language. The current
language has access to, and control over the user RAM, which it can
allocate to users e.g. for BASIC programs or word processing text.

While the one language is active any other ROM offering a service may
be called upon as is appropriate. When a request for a service is
generated the operating system interrogates each paged ROM in turn
until the request is acknowledged and acted upon. Different types of
request are indicated to each ROM by the operating system entering the
service entry point of that ROM with an accumulator value representing
the reason. These calls are called paged ROM service calls. If the service
entry point is entered with A=7 this indicates that someone has asked
the operating system for an OSBYTE call which the operating system
failed to recognise and so is now asking the paged ROMs if they claim it.
If a service call is recognised then the ROM should act upon it and clear
the accumulator before returning control back to the operating system. If
the ROM does not wish to claim the call it should return control to the
operating system with the accumulator value unchanged.

There are two sets of paged ROMs, service ROMs and language ROMs.
All language ROMs should respond to paged ROM service calls and so
should be service ROMs as well. BASIC is an exception to this rule and
the operating system recognises it by virtue of the fact that it is a
language ROM not offering a service entry.

                                   283
