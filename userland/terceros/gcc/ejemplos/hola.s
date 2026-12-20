# hola.s - un hola mundo en ensamblador de i386 (sintaxis de AT&T) para el SaguiOS.
# Ensamblar y enlazar a mano (D647):
#   as -o hola.o hola.s
#   ld -o hola /apps/lib/gcc/i686-pc-linux-gnu/13.3.0/crt1.o hola.o \
#      /apps/lib/gcc/i686-pc-linux-gnu/13.3.0/libc.a -T /apps/gcc/sagui/programa.ld -m elf_i386 \
#      --no-warn-rwx-segments
# o, más fácil:  gcc -o hola hola.s
        .text
        .globl  main
main:
        pushl   $mensaje
        call    puts            # puts de la libc del SaguiOS
        addl    $4, %esp
        xorl    %eax, %eax      # main devuelve 0
        ret

        .section .rodata
mensaje:
        .asciz  "Hola desde as y ld dentro del SaguiOS"

        .section .note.GNU-stack,"",@progbits    # la pila no es ejecutable
