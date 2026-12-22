// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "Sq80BinaryData.h"
#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>

namespace sq80_ui {

// Embedded SIL OFL 1.1 typefaces managed via DeletedAtShutdown for clean DAW unload.
struct Sq80Fonts {
    struct Holder final : private juce::DeletedAtShutdown {
        juce::Typeface::Ptr archivoCondBold = juce::Typeface::createSystemTypefaceFor(
            Sq80BinaryData::ArchivoCondensedBold_ttf, Sq80BinaryData::ArchivoCondensedBold_ttfSize);
        juce::Typeface::Ptr archivoCondBoldItalic = juce::Typeface::createSystemTypefaceFor(
            Sq80BinaryData::ArchivoCondensedBoldItalic_ttf, Sq80BinaryData::ArchivoCondensedBoldItalic_ttfSize);
        juce::Typeface::Ptr archivoSemiCondBold = juce::Typeface::createSystemTypefaceFor(
            Sq80BinaryData::ArchivoSemiCondensedBold_ttf, Sq80BinaryData::ArchivoSemiCondensedBold_ttfSize);
        juce::Typeface::Ptr archivoBoldItalic = juce::Typeface::createSystemTypefaceFor(
            Sq80BinaryData::ArchivoBoldItalic_ttf, Sq80BinaryData::ArchivoBoldItalic_ttfSize);
        juce::Typeface::Ptr archivoSemiBoldItalic = juce::Typeface::createSystemTypefaceFor(
            Sq80BinaryData::ArchivoSemiBoldItalic_ttf, Sq80BinaryData::ArchivoSemiBoldItalic_ttfSize);
        juce::Typeface::Ptr jostBold = juce::Typeface::createSystemTypefaceFor(
            Sq80BinaryData::JostBold_ttf, Sq80BinaryData::JostBold_ttfSize);
        juce::Typeface::Ptr jostSemiBold = juce::Typeface::createSystemTypefaceFor(
            Sq80BinaryData::JostSemiBold_ttf, Sq80BinaryData::JostSemiBold_ttfSize);
        juce::Typeface::Ptr mono = juce::Typeface::createSystemTypefaceFor(
            Sq80BinaryData::JetBrainsMonoMedium_ttf, Sq80BinaryData::JetBrainsMonoMedium_ttfSize);

        ~Holder() override { instance_ = nullptr; }

        static const Holder& get() {
            if (instance_ == nullptr)
                instance_ = new Holder();
            return *instance_;
        }

    private:
        static inline Holder* instance_ = nullptr;
    };

    static const juce::Typeface::Ptr& archivoCondBold()       { return Holder::get().archivoCondBold; }
    static const juce::Typeface::Ptr& archivoCondBoldItalic() { return Holder::get().archivoCondBoldItalic; }
    static const juce::Typeface::Ptr& archivoSemiCondBold()   { return Holder::get().archivoSemiCondBold; }
    static const juce::Typeface::Ptr& archivoBoldItalic()     { return Holder::get().archivoBoldItalic; }
    static const juce::Typeface::Ptr& archivoSemiBoldItalic() { return Holder::get().archivoSemiBoldItalic; }
    static const juce::Typeface::Ptr& jostBold()              { return Holder::get().jostBold; }
    static const juce::Typeface::Ptr& jostSemiBold()          { return Holder::get().jostSemiBold; }
    static const juce::Typeface::Ptr& mono()                  { return Holder::get().mono; }

    static juce::Font make(const juce::Typeface::Ptr& tf, float height, float tracking = 0.0f) {
        return juce::Font(juce::FontOptions(tf).withHeight(height).withKerningFactor(tracking));
    }
};

} // namespace sq80_ui
