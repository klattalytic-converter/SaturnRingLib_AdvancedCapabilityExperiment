// Prints scu-dsp.html and scsp-dsp.html to PDF with Chromium (Playwright).
const { chromium } = require('playwright');
const path = require('path');
(async () => {
  const browser = await chromium.launch();
  for (const name of ['scu-dsp', 'scsp-dsp']) {
    const page = await browser.newPage();
    await page.goto('file://' + path.resolve(__dirname, name + '.html'));
    await page.evaluate(() => document.fonts.ready);
    await page.pdf({ path: path.resolve(__dirname, name + '.pdf'), preferCSSPageSize: true, printBackground: true });
    await page.close();
  }
  await browser.close();
})();
