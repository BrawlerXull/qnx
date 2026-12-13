// Launches a real VS Code with this extension and runs suite.js inside it.
const fs = require('fs');
const path = require('path');
const { runTests, downloadAndUnzipVSCode } = require('@vscode/test-electron');

(async () => {
  try {
    let exe = await downloadAndUnzipVSCode(process.env.VSCODE_VERSION || 'stable');
    // Newer macOS builds name the binary "Code" rather than "Electron".
    if (!fs.existsSync(exe) && fs.existsSync(path.join(path.dirname(exe), 'Code'))) exe = path.join(path.dirname(exe), 'Code');
    await runTests({
      vscodeExecutablePath: exe,
      extensionDevelopmentPath: path.resolve(__dirname, '../..'),
      extensionTestsPath: path.resolve(__dirname, 'suite.js'),
      launchArgs: [path.resolve(__dirname, '../workspace'), '--disable-extensions', '--disable-workspace-trust'],
    });
  } catch (e) {
    console.error(e);
    process.exit(1);
  }
})();
