// Batería de medida del QuickJS (D684): cada prueba imprime «T nombre ms suma» (la suma comprueba que el
// resultado no cambia con las banderas de compilación).
function t(nombre, f) {
    var a = Date.now(), r = f(), ms = Date.now() - a;
    print("T " + nombre + " " + ms + " " + r);
}
t("bucle", function () { var s = 0; for (var i = 0; i < 300000000; i++) { s = (s + i * 3) | 0; } return s; });
t("fib", function () { function fib(n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); } return fib(31); });
t("float", function () { var s = 0; for (var i = 1; i < 3000000; i++) s += Math.sqrt(i) * Math.sin(i); return Math.round(s); });
t("cadenas", function () { var s = ""; for (var i = 0; i < 200000; i++) s += "ab" + i; return s.split("a").join("-").replace(/b(\d)/g, "$1").length; });
t("array", function () { var a = []; for (var i = 0; i < 600000; i++) a.push((i * 7919) % 10007); a.sort(function (x, y) { return x - y; }); return a.map(function (x) { return x + 1; }).reduce(function (p, c) { return p + c; }, 0); });
t("objetos", function () { var m = new Map(), o = {}; for (var i = 0; i < 400000; i++) { m.set("k" + i, i); o["p" + (i % 500)] = i; } var s = 0; m.forEach(function (v) { s += v; }); return s + Object.keys(o).length; });
t("regexp", function () { var n = 0, re = /([a-z]+)(\d+)-(\d+)@x\.org/; for (var i = 0; i < 300000; i++) { var m = re.exec("usuario" + i + "-" + i + "@x.org"); if (m) n += m[3].length; } return n; });
t("json", function () { var o = []; for (var i = 0; i < 40000; i++) o.push({ id: i, n: "nombre" + i, l: [1, 2, 3], x: { a: i % 7 } }); var s = JSON.stringify(o); return JSON.parse(s).length + s.length; });
t("clases", function () { class A { constructor(x) { this.x = x; } get d() { return this.x * 2; } m() { return this.d + 1; } } class B extends A { m() { return super.m() + 1; } } var s = 0; for (var i = 0; i < 1500000; i++) s += new B(i).m(); return s; });
