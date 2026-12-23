// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
// HTML -> A5 PDF with page numbers (Playwright / Chromium).
//   node manual/render_pdf.js in.html out.pdf
const { chromium } = require('playwright');

(async () => {
  const [input, output, opt] = process.argv.slice(2);
  const footer = opt !== '--no-footer';
  const browser = await chromium.launch();
  const page = await browser.newPage();
  await page.goto('file://' + require('path').resolve(input), { waitUntil: 'load' });
  await page.pdf({
    path: output,
    format: 'A5',
    printBackground: true,
    preferCSSPageSize: true,
    displayHeaderFooter: footer,
    headerTemplate: '<span></span>',
    // page numbers from the contents on (the cover is made without them)
    footerTemplate:
      '<div style="width:100%;font-size:6.5pt;color:#8a9798;font-family:Noto Sans CJK JP,sans-serif;' +
      'padding:0 11mm;display:flex;justify-content:space-between;">' +
      '<span>MINUET DAP PICO 取扱説明書</span><span class="pageNumber"></span></div>',
  });
  await browser.close();
})();
