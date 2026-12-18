// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sq80BinaryData.h"
#include <juce_graphics/juce_graphics.h>

namespace sq80_ui {

// Embedded SIL OFL 1.1 static typefaces (zero system-font reliance).
struct Sq80Fonts {
    static const juce::Typeface::Ptr& archivoCondBold() {
        static const juce::Typeface::Ptr tf = juce::Typeface::createSystemTypefaceFor(
            Sq80BinaryData::ArchivoCondensedBold_ttf, Sq80BinaryData::ArchivoCondensedBold_ttfSize);
        return tf;
    }

    static const juce::Typeface::Ptr& archivoCondBoldItalic() {
        static const juce::Typeface::Ptr tf = juce::Typeface::createSystemTypefaceFor(
            Sq80BinaryData::ArchivoCondensedBoldItalic_ttf, Sq80BinaryData::ArchivoCondensedBoldItalic_ttfSize);
        return tf;
    }

    static const juce::Typeface::Ptr& archivoSemiCondBold() {
        static const juce::Typeface::Ptr tf = juce::Typeface::createSystemTypefaceFor(
            Sq80BinaryData::ArchivoSemiCondensedBold_ttf, Sq80BinaryData::ArchivoSemiCondensedBold_ttfSize);
        return tf;
    }

    static const juce::Typeface::Ptr& archivoBoldItalic() {
        static const juce::Typeface::Ptr tf = juce::Typeface::createSystemTypefaceFor(
            Sq80BinaryData::ArchivoBoldItalic_ttf, Sq80BinaryData::ArchivoBoldItalic_ttfSize);
        return tf;
    }

    static const juce::Typeface::Ptr& archivoSemiBoldItalic() {
        static const juce::Typeface::Ptr tf = juce::Typeface::createSystemTypefaceFor(
            Sq80BinaryData::ArchivoSemiBoldItalic_ttf, Sq80BinaryData::ArchivoSemiBoldItalic_ttfSize);
        return tf;
    }

    static const juce::Typeface::Ptr& jostBold() {
        static const juce::Typeface::Ptr tf = juce::Typeface::createSystemTypefaceFor(
            Sq80BinaryData::JostBold_ttf, Sq80BinaryData::JostBold_ttfSize);
        return tf;
    }

    static const juce::Typeface::Ptr& jostSemiBold() {
        static const juce::Typeface::Ptr tf = juce::Typeface::createSystemTypefaceFor(
            Sq80BinaryData::JostSemiBold_ttf, Sq80BinaryData::JostSemiBold_ttfSize);
        return tf;
    }

    static const juce::Typeface::Ptr& mono() {
        static const juce::Typeface::Ptr tf = juce::Typeface::createSystemTypefaceFor(
            Sq80BinaryData::JetBrainsMonoMedium_ttf, Sq80BinaryData::JetBrainsMonoMedium_ttfSize);
        return tf;
    }

    static juce::Font make(const juce::Typeface::Ptr& tf, float height, float tracking = 0.0f) {
        return juce::Font(juce::FontOptions(tf).withHeight(height).withKerningFactor(tracking));
    }
};

} // namespace sq80_ui
