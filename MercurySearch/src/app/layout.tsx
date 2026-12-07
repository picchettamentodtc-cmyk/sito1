import type { Metadata } from "next";
import localFont from "next/font/local";
import { Suspense } from "react";
import { SiteFooter } from "@/components/SiteFooter";
import { SiteHeader } from "@/components/SiteHeader";
import "./globals.css";

const outfit = localFont({
  src: "./fonts/Outfit-wght.ttf",
  variable: "--font-outfit",
  weight: "100 900",
  display: "swap",
  adjustFontFallback: "Arial",
});

const fraunces = localFont({
  src: "./fonts/Fraunces-wght.ttf",
  variable: "--font-fraunces",
  weight: "100 900",
  display: "swap",
  adjustFontFallback: "Times New Roman",
});

export const metadata: Metadata = {
  title: {
    default: "MercurySearch",
    template: "%s · MercurySearch",
  },
  description:
    "Shop clothes, perfumes, apparel, and streetwear. A demonstration store with a session cart and checkout.",
};

export default function RootLayout({ children }: LayoutProps<"/">) {
  return (
    <html lang="en" className={`${outfit.variable} ${fraunces.variable}`}>
      <body>
        <a className="skip" href="#content">
          Skip to content
        </a>
        <Suspense fallback={<div className="headerSpace" aria-hidden="true" />}>
          <SiteHeader />
        </Suspense>
        <div id="content" className="content">
          {children}
        </div>
        <SiteFooter />
      </body>
    </html>
  );
}
