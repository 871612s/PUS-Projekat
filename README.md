Temperature Sensor Character Device — QEMU Setup and Tests

Ovaj projekat implementira simulirani temperaturni senzor i Linux character-device driver za ARM64 QEMU sistem.

README opisuje ceo postupak: build na Ubuntu hostu, pokretanje QEMU-a, preuzimanje fajlova u guest sistem, učitavanje kernel modula i izvršavanje testova.
1. Arhitektura

    sensor_emulator.py — Python proces koji simulira temperaturni senzor i šalje merenja kernel driver-u.
    sensor_control.py — userspace kontrolni program koji komunicira sa emulatorom preko Unix domain socket-a.
    mychardev.ko — Linux character-device driver koji kreira /dev/tempsensor.
    sensor_writer / sensor_reader — C programi za upis i čitanje temperature.
    sensor_poll_reader / sensor_poll_monitor — C programi za testiranje poll() interfejsa.
    sensor_raw_write — direktno šalje vrednost kernel driver-u, bez temperaturne validacije iz sensor_writer.
    sensor_burst_writer — brzo šalje veliki broj merenja radi ispitivanja latest-value / event-coalescing ponašanja.

Driver čuva trenutno merenje, min/max statistiku, alarmni prag, alarm status i brojač merenja. poll() obaveštava userspace kada je dostupno novije merenje. Driver trenutno ne koristi FIFO bafer: ako reader ne stigne da pročita međuvrednosti, one mogu biti zamenjene novijim stanjem.
2. Potrebno okruženje
Ubuntu host

Potrebni su:

    QEMU (qemu-system-aarch64),
    Python 3,
    Buildroot projekat sa ARM64 toolchain-om i kernel build-om,
    source direktorijum ~/embedded/mychardev.

U ~/embedded/mychardev treba da se nalaze najmanje:
Makefile
mychardev.c
mychardev_ioctl.h
build_and_serve.py
sensor_writer.c
sensor_reader.c
sensor_raw_write.c
sensor_poll_reader.c
sensor_poll_monitor.c
sensor_burst_writer.c
sensor_emulator.py
sensor_control.py

chardev_test.c i chardev_poll_test.c pripadaju ranijem /dev/mydevice projektu i nisu deo ovog temperature-sensor build-a.
QEMU guest

QEMU koristi Buildroot ARM64 image:
output/images/Image
output/images/rootfs.ext4

Guest mora imati wget, python3, sh, insmod, rmmod i potrebne kernel module utilities. Python emulator koristi standardne Python module (socketserver, socket, threading, struct, math, os).
3. Build i HTTP server na Ubuntu hostu

Otvori terminal na Ubuntu hostu:
cd ~/embedded/mychardev
python3 build_and_serve.py

build_and_serve.py:

    Generiše QEMU shell skripte navedene u nastavku.
    Kompajlira ARM64 userspace C programe pomoću Buildroot cross-compiler-a.
    Izvršava make clean i make za mychardev.ko.
    Proverava Python sintaksu.
    Pokreće HTTP server na portu 8000, vezan za 0.0.0.0.

Očekivani završni ispis sadrži:
BUILD COMPLETED SUCCESSFULLY
HTTP address: http://10.0.2.2:8000
Starting HTTP server...

Ostavi ovaj host terminal otvoren dok QEMU preuzima fajlove. HTTP server se zaustavlja sa Ctrl+C.
4. Pokretanje QEMU-a

U drugom Ubuntu terminalu:
cd ~/embedded/buildroot

qemu-system-aarch64 \
    -accel tcg \
    -M virt \
    -cpu cortex-a53 \
    -m 1024 \
    -smp 1 \
    -nographic \
    -kernel output/images/Image \
    -append "rootwait root=/dev/vda console=ttyAMA0" \
    -netdev user,id=eth0 \
    -device virtio-net-device,netdev=eth0 \
    -drive file=output/images/rootfs.ext4,if=none,format=raw,id=hd0 \
    -device virtio-blk-device,drive=hd0

Kada se Buildroot podigne, prijavi se kao root.

QEMU user-mode networking omogućava guest-u da pristupi host-u preko 10.0.2.2. Zato QEMU preuzima fajlove sa http://10.0.2.2:8000.
5. Prvo preuzimanje i učitavanje driver-a u QEMU-u

U QEMU root shell-u pokreni sledeću komandu. Ona preuzima početnu skriptu, daje joj execute dozvolu i pokreće je:
wget -O /root/start_kernel_module.sh http://10.0.2.2:8000/start_kernel_module.sh && \
chmod +x /root/start_kernel_module.sh && \
sh /root/start_kernel_module.sh

start_kernel_module.sh automatski preuzima u /root:
sensor_writer
sensor_reader
sensor_raw_write
sensor_poll_reader
sensor_poll_monitor
sensor_burst_writer
mychardev.ko
sensor_emulator.py
sensor_control.py
sensor.sh
run_test.sh
run_poll_test.sh
run_burst_poll_test.sh
run_full_system_test.sh
run_sensor_tests.sh

Zatim podešava execute dozvole, uklanja prethodno učitani mychardev modul ako postoji i učitava novi:
rmmod mychardev       # izvršava se samo ako je modul već učitan
insmod /root/mychardev.ko

Driver treba da kreira uređaj:
/dev/tempsensor

Skripta proverava da li je /dev/tempsensor kreiran. Nije potrebno ručno kompajlirati ili kopirati C programe unutar QEMU-a.
6. Pokretanje testova

Glavni test runner je run_sensor_tests.sh.

Pokretanje svih testova:
sh run_sensor_tests.sh

Runner prihvata opcioni broj. Broj označava poslednji test koji treba pokrenuti; testovi počinju od 0 i izvršavaju se redom:
Komanda	Testovi koji se izvršavaju
sh run_sensor_tests.sh 0	0
sh run_sensor_tests.sh 1	0, 1
sh run_sensor_tests.sh 2	0, 1, 2
sh run_sensor_tests.sh 3	0, 1, 2, 3
sh run_sensor_tests.sh	Svi testovi: 0, 1, 2, 3
Test 0 — osnovne driver operacije
sh run_test.sh

Proverava read(), write(), GET ioctl operacije, SET_THRESHOLD, RESET_STATS, alarm, min/max statistiku i odbijanje nevalidnih vrednosti kroz sensor_writer.
Test 1 — kontinuirani poll
sh run_poll_test.sh

Pokreće sensor_poll_monitor, a zatim šalje šest temperatura. Reader čeka događaje preko poll() i čita svako merenje. Test očekuje šest pročitanih merenja.
Test 2 — burst / brzi upisi
sh run_burst_poll_test.sh 10000

Pokreće monitor i zatim šalje 10.000 upisa bez pauze. Test prikazuje broj upisa i broj pročitanih uzoraka. Broj pročitanih uzoraka nije determinističan: zavisi od raspoređivanja procesa i brzine reader-a. Ovo demonstrira da driver trenutno čuva najnoviju vrednost, a ne FIFO istoriju svih merenja.

Može se promeniti broj upisa:
sh run_burst_poll_test.sh 1000
sh run_burst_poll_test.sh 50000
Test 3 — kompletna integracija
sh run_full_system_test.sh

Pokreće Python emulator ako već nije pokrenut, postavlja alarmni prag, pokreće sensor_poll_monitor, menja temperaturu kroz sensor.sh / sensor_control.py, proverava nevalidnu temperaturu i prikazuje konačno stanje driver-a.
7. Ručno upravljanje Python emulatorom

Emulator se može kontrolisati nezavisno od test runner-a:
sh sensor.sh start
sh sensor.sh status
sh sensor.sh get
sh sensor.sh set 42.5
sh sensor.sh get
sh sensor.sh logs
sh sensor.sh stop

Primer očekivanog izlaza:
OK
TEMP 42.500

Dozvoljeni temperaturni opseg je od -40.000 °C do 125.000 °C.

Emulator komunicira sa sensor_control.py preko Unix domain socket-a:
/tmp/sensor_emulator.sock

A prema kernel driver-u šalje četvorobajtnu int32 vrednost u milistepenima Celzijusa preko /dev/tempsensor.
8. Ručno testiranje C programa

Primeri:
./sensor_writer 25.5
./sensor_reader

./sensor_reader --set-threshold 30
./sensor_writer 30
./sensor_reader

./sensor_reader --reset-stats
./sensor_reader

Za direktnu proveru kernel validacije, bez userspace opsežne provere iz sensor_writer:
./sensor_raw_write -40001
./sensor_raw_write -40000
./sensor_raw_write 125000
./sensor_raw_write 125001

Vrednosti -40001 i 125001 treba da budu odbijene kernel greškom -ERANGE; granične vrednosti -40000 i 125000 treba da budu prihvaćene.
9. Troubleshooting
wget: can't connect to remote host (10.0.2.2): Connection refused

Proveri da li python3 build_and_serve.py i dalje radi na Ubuntu host-u i da li HTTP server sluša na portu 8000. Host terminal sa serverom mora ostati otvoren.
HTTP/1.0 404 File not found

Pokreni build_and_serve.py iz ~/embedded/mychardev. HTTP server izlaže fajlove iz tog direktorijuma. Skripta generiše .sh fajlove u istom direktorijumu pre pokretanja servera.
Failed to open /dev/tempsensor

Proveri da li je modul učitan:
ls /sys/module/mychardev
ls -l /dev/tempsensor

Ako modul nije učitan, ponovo pokreni:
sh /root/start_kernel_module.sh
Inappropriate ioctl for device

Proveri da li je preuzet i učitan najnoviji mychardev.ko i da li se koristi odgovarajući mychardev_ioctl.h prilikom build-a userspace programa.
Emulator ne može da se pokrene

Proveri da li je driver učitan i da li Python 3 postoji:
python3 --version
ls -l /dev/tempsensor
sh sensor.sh status
sh sensor.sh logs
10. Važne napomene

    build_and_serve.py se pokreće na Ubuntu host-u, ne u QEMU guest-u.
    start_kernel_module.sh i run_sensor_tests.sh se izvršavaju u QEMU guest-u.
    HTTP server na Ubuntu host-u mora biti aktivan tokom preuzimanja fajlova.
    /dev/tempsensor se kreira učitavanjem kernel modula.
    sensor_writer radi temperaturnu validaciju u userspace-u; sensor_raw_write služi za proveru validacije u kernel-u.
    Burst test ne očekuje da reader pročita svaki upis. Trenutna implementacija je latest-value model, ne FIFO.
    Ako se run_full_system_test.sh pokrene dok emulator već radi, skripta ga ostavlja pokrenutog. Ako ga je sama pokrenula, na kraju ga zaustavlja.

11. Brzi postupak od početka do kraja

Ubuntu host — terminal 1:
cd ~/embedded/mychardev
python3 build_and_serve.py

Ubuntu host — terminal 2:
cd ~/embedded/buildroot

qemu-system-aarch64 \
    -accel tcg \
    -M virt \
    -cpu cortex-a53 \
    -m 1024 \
    -smp 1 \
    -nographic \
    -kernel output/images/Image \
    -append "rootwait root=/dev/vda console=ttyAMA0" \
    -netdev user,id=eth0 \
    -device virtio-net-device,netdev=eth0 \
    -drive file=output/images/rootfs.ext4,if=none,format=raw,id=hd0 \
    -device virtio-blk-device,drive=hd0

QEMU guest — root shell:
wget -O /root/start_kernel_module.sh http://10.0.2.2:8000/start_kernel_module.sh && \
chmod +x /root/start_kernel_module.sh && \
sh /root/start_kernel_module.sh

sh run_sensor_tests.sh

To run only the first two tests (0 and 1):
sh run_sensor_tests.sh 1

To run only the full-system integration test directly:
sh run_full_system_test.sh
