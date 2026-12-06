// SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only

let input = "";
process.stdin.setEncoding("utf8");
process.stdin.on("data", (chunk) => { input += chunk; });
process.stdin.on("end", () => {
  let req = {};
  try { req = JSON.parse(input); } catch (e) { req = {}; }
  const names = { smile: "😄", rocket: "🚀", heart: "❤️" };
  const name = String(req.match || "");
  const glyph = names[name] || "❓";
  process.stdout.write(JSON.stringify({ html: `<span class="emoji" data-name="${name}">${glyph}</span>` }));
});
