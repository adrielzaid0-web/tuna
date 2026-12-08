#include "PluginEditor.h"

namespace
{
const juce::Colour background (0xff1d2328), panel (0xff283037), accent (0xffff9f43),
                   textColour (0xffeef2f4), dim (0xff8d9aa3);

juce::String solfege (int pc)
{
    static const char* n[] = { "Do", "Do#", "Re", "Re#", "Mi", "Fa", "Fa#", "Sol", "Sol#", "La", "La#", "Si" };
    return n[pc % 12];
}

juce::String keyName (const keydet::Candidate& c)
{
    return juce::String (keydet::noteName (c.root)) + (c.minor ? " menor" : " mayor");
}

juce::Font font (float height, bool bold = false)
{
    return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
}
}

DetectorEditor::DetectorEditor (DetectorProcessor& p) : AudioProcessorEditor (p), processor (p)
{
    for (auto* b : { &openButton, &listenButton, &clearButton })
    {
        b->setColour (juce::TextButton::buttonColourId, panel);
        b->setColour (juce::TextButton::textColourOffId, textColour);
        addAndMakeVisible (*b);
    }
    openButton.setButtonText (utf8 ("Abrir sample…"));
    clearButton.setButtonText ("Borrar");

    openButton.onClick = [this] { chooseFile(); };
    listenButton.onClick = [this] { processor.setListening (! processor.isListening()); timerCallback(); };
    clearButton.onClick = [this] { processor.clear(); timerCallback(); };

    setSize (520, 430);
    timerCallback();
    startTimerHz (15);
}

void DetectorEditor::timerCallback()
{
    shown = processor.getSnapshot();
    listenButton.setButtonText (processor.isListening() ? "Detener" : "Escuchar canal");
    listenButton.setColour (juce::TextButton::buttonColourId,
                            processor.isListening() ? juce::Colour (0xffb3452f) : panel);
    repaint();
}

void DetectorEditor::chooseFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Elige un sample", juce::File(),
                                                   processor.getFileWildcard());
    juce::Component::SafePointer<DetectorEditor> safe (this);

    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe] (const juce::FileChooser& fc)
                          {
                              if (safe != nullptr && fc.getResult().existsAsFile())
                                  safe->processor.analyseFile (fc.getResult());
                          });
}

void DetectorEditor::filesDropped (const juce::StringArray& files, int, int)
{
    dragging = false;
    if (! files.isEmpty())
        processor.analyseFile (juce::File (files[0]));
    repaint();
}

void DetectorEditor::resized()
{
    auto row = getLocalBounds().reduced (16).removeFromBottom (34);
    const int w = (row.getWidth() - 20) / 3;
    openButton.setBounds (row.removeFromLeft (w));
    row.removeFromLeft (10);
    listenButton.setBounds (row.removeFromLeft (w));
    row.removeFromLeft (10);
    clearButton.setBounds (row);
}

void DetectorEditor::paint (juce::Graphics& g)
{
    using keydet::Kind;
    const auto& r = shown.result;

    g.fillAll (background);
    auto area = getLocalBounds().reduced (16);
    area.removeFromBottom (46);

    g.setColour (dim);
    g.setFont (font (14.0f));
    g.drawFittedText (shown.message, area.removeFromTop (20), juce::Justification::centred, 1);

    juce::String title = "--", subtitle, details;
    if (r.kind == Kind::Key)
    {
        const auto& k = r.best[0];
        title = keyName (k);
        subtitle = solfege (k.root) + (k.minor ? " menor" : " mayor");

        const int relRoot = (k.root + (k.minor ? 3 : 9)) % 12;
        details = "Relativa: " + keyName ({ relRoot, ! k.minor, 0.0 })
                + "   |   Camelot " + juce::String (keydet::camelotNumber (k.root, k.minor))
                + (k.minor ? "A" : "B")
                + "\nOtras opciones: " + keyName (r.best[1]) + ", " + keyName (r.best[2]);
    }
    else if (r.kind == Kind::Notes && ! r.notes.empty())
    {
        juce::StringArray names;
        for (int n : r.notes)
            names.add (keydet::noteName (n));
        title = names.joinIntoString (" + ");
        subtitle = names.size() == 1 ? "Nota: " + solfege (r.notes[0]) : juce::String ("Dos notas");
        details = utf8 ("Muy pocas notas para saber si es mayor o menor");
    }
    else if (r.kind == Kind::Atonal)
    {
        subtitle = utf8 ("Sin tonalidad clara");
        details = utf8 ("Suena a percusión o ruido");
    }

    g.setColour (accent);
    g.setFont (font (52.0f, true));
    g.drawFittedText (title, area.removeFromTop (66), juce::Justification::centred, 1);

    g.setColour (textColour);
    g.setFont (font (20.0f));
    g.drawFittedText (subtitle, area.removeFromTop (26), juce::Justification::centred, 1);

    g.setColour (dim);
    g.setFont (font (14.0f));
    g.drawFittedText (details, area.removeFromTop (42), juce::Justification::centred, 2);

    juce::String meters;
    if (r.kind == Kind::Key)
    {
        meters = "Confianza: " + juce::String (r.confidence > 0.65 ? "alta" : r.confidence > 0.35 ? "media" : "baja");
    }
    if (r.kind == Kind::Key || r.kind == Kind::Notes)
    {
        const int cents = juce::roundToInt (r.tuningCents);
        meters << (meters.isEmpty() ? "" : "   |   ")
               << utf8 ("Afinación: ") << (cents > 0 ? "+" : "") << cents << " cents (A = "
               << juce::String (440.0 * std::pow (2.0, r.tuningCents / 1200.0), 1) << " Hz)";
    }
    g.setColour (textColour);
    g.drawFittedText (meters, area.removeFromTop (22), juce::Justification::centred, 1);

    // Barras con la fuerza de cada nota; en naranja las de la escala detectada.
    area.removeFromTop (8);
    auto labels = area.removeFromBottom (20);
    const float barWidth = (float) area.getWidth() / 12.0f;
    const auto scale = keydet::scaleNotes (r.best[0].root, r.best[0].minor);

    for (int i = 0; i < 12; ++i)
    {
        bool highlighted = false;
        if (r.kind == Kind::Key)
            highlighted = std::find (scale.begin(), scale.end(), i) != scale.end();
        else if (r.kind == Kind::Notes)
            highlighted = std::find (r.notes.begin(), r.notes.end(), i) != r.notes.end();

        const float x = (float) area.getX() + (float) i * barWidth;
        const float h = 3.0f + (float) r.chroma[(size_t) i] * (float) (area.getHeight() - 3);

        g.setColour (panel);
        g.fillRoundedRectangle (x + 3, (float) area.getY(), barWidth - 6, (float) area.getHeight(), 3.0f);
        g.setColour (highlighted ? accent : dim);
        g.fillRoundedRectangle (x + 3, (float) area.getBottom() - h, barWidth - 6, h, 3.0f);

        g.setColour (highlighted ? textColour : dim);
        g.drawText (keydet::noteName (i), juce::Rectangle<float> (x, (float) labels.getY(), barWidth, 20.0f),
                    juce::Justification::centred);
    }

    if (dragging)
    {
        g.setColour (accent);
        g.drawRect (getLocalBounds().reduced (4), 3);
    }
}
