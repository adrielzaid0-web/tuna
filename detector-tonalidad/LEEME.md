# Detector de Tonalidad (VST3 para FL Studio)

## 1. Conseguir el plugin compilado (gratis, sin instalar programas)

1. Crea una cuenta en https://github.com y un repositorio nuevo (botón **New**).
2. Descomprime el zip. En el repositorio, pulsa **uploading an existing file** y arrastra
   **todo lo que está dentro** de la carpeta `detector-tonalidad`, incluida `.github`.
   Confirma con **Commit changes**.
3. Abre la pestaña **Actions**. Verás "Compilar plugin" en marcha (tarda varios minutos).
4. Cuando salga en verde, ábrelo y abajo, en **Artifacts**, descarga
   `DetectorTonalidad-Windows` (o `-Mac`).

Si no aparece nada en Actions, la carpeta `.github` no se subió. Usa **Add file > Create new file**,
escribe como nombre `.github/workflows/compilar.yml` y pega el contenido de ese archivo.
(En Mac, pulsa Cmd+Shift+. para ver carpetas que empiezan con punto.)

Si sale en rojo, copia el mensaje de error y pásamelo.

## 2. Instalar

**Windows:** copia la carpeta `Detector de Tonalidad.vst3` completa en
`C:\Program Files\Common Files\VST3\`

**Mac:** descomprime y copia `Detector de Tonalidad.vst3` en `/Library/Audio/Plug-Ins/VST3/`.
Como no está firmado, ejecuta en Terminal:
`sudo xattr -cr "/Library/Audio/Plug-Ins/VST3/Detector de Tonalidad.vst3"`

**En FL Studio:** Options > Manage plugins > **Find installed plugins**.
Aparece como efecto con el nombre "Detector de Tonalidad".

## 3. Usar

Ponlo en un slot de efectos del Mixer (en el Master, o en cualquier canal).

- **Un sample:** arrástralo a la ventana o usa **Abrir sample…**
  (WAV, AIFF, MP3, FLAC, OGG). Si arrastrar desde el navegador de FL no responde,
  arrastra desde el Explorador de Windows o usa el botón.
- **Lo que suena:** pulsa **Escuchar canal**, dale play y deja sonar 10 a 20 segundos.
  Pulsa **Detener** para quedarte con el resultado. Analiza los últimos 30 segundos.

## Cómo leer el resultado

- **Tonalidad** (p. ej. A menor) y las barras en naranja: las notas de esa escala.
- **Relativa:** usa las mismas notas, así que es la confusión más habitual.
- **Confianza baja:** prueba las "otras opciones" de oído.
- **Una sola nota** (808, one-shot): muestra la nota, útil para afinar.
- **Afinación:** cuánto se desvía el sample de A = 440 Hz.

## Limitaciones

- Solo distingue mayor y menor (no modos como frigio o dórico).
- Los loops con mucha batería, los cambios de tonalidad o los 808 con mucho
  slide pueden dar errores.

## Para programadores

    cmake -B build
    cmake --build build --config Release
    ctest --test-dir build -C Release

La detección está en `Source/KeyDetector.h`. Usa JUCE 9, que tiene licencia propia
(AGPLv3 o comercial): revísala antes de distribuir o vender el plugin.
