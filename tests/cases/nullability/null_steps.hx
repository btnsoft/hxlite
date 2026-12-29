class Main { static var st:Null<Int>; var fl:Null<Int>; function new() {}
 static function t(n:String, f:() -> Dynamic) try Sys.println(n + " " + f()) catch (e:Dynamic) Sys.println(n + " E " + e);
 static function main() { var o = new Main(); var ar:Array<Null<Int>> = [null];
  t("post stmt", () -> { var n:Null<Int> = null; n++; return n; });
  t("post stmt used later", () -> { var n:Null<Int> = null; n++; n; });
  t("post val", () -> { var n:Null<Int> = null; var k = n++; return k; });
  t("pre stmt", () -> { var n:Null<Int> = null; ++n; return n; });
  t("pre val", () -> { var n:Null<Int> = null; var k = ++n; return k; });
  t("dec stmt", () -> { var n:Null<Int> = null; n--; return n; });
  t("dec val", () -> { var n:Null<Int> = null; var k = n--; return k; });
  t("predec val", () -> { var n:Null<Int> = null; var k = --n; return k; });
  t("ret post", () -> { var n:Null<Int> = null; return n++; });
  t("ret pre", () -> { var n:Null<Int> = null; return ++n; });
  t("capt post", () -> { var n:Null<Int> = null; var g = () -> n; n++; return g(); });
  t("capt in", () -> { var n:Null<Int> = null; var g = () -> { n++; }; g(); return n; });
  t("capt in val", () -> { var n:Null<Int> = null; var g = () -> n++; return g(); });
  t("+=", () -> { var n:Null<Int> = null; n += 1; return n; });
  t("+= val", () -> { var n:Null<Int> = null; return n += 1; });
  t("static", () -> { st++; return st; }); t("static pre", () -> { return ++st; }); t("static +=", () -> { return st += 1; });
  t("field", () -> { o.fl++; return o.fl; }); t("field pre", () -> { return ++o.fl; }); t("field +=", () -> { return o.fl += 1; });
  t("arr", () -> { ar[0]++; return ar[0]; }); t("arr pre", () -> { return ++ar[0]; }); t("arr +=", () -> { return ar[0] += 1; });
  t("dyn post", () -> { var n:Dynamic = null; n++; return n; }); t("dyn val", () -> { var n:Dynamic = null; return n++; }); t("dyn pre", () -> { var n:Dynamic = null; return ++n; });
  t("float", () -> { var n:Null<Float> = null; n++; return n; }); t("float val", () -> { var n:Null<Float> = null; return n++; });
  t("str dyn", () -> { var n:Dynamic = "a"; n++; return n; }); t("str dyn val", () -> { var n:Dynamic = "a"; return n++; }); t("str dyn pre", () -> { var n:Dynamic = "a"; return ++n; });
  t("dyn field", () -> { var n:Dynamic = {a: null}; n.a++; return n; }); t("dyn field s", () -> { var n:Dynamic = {a: "q"}; n.a++; return n; }); 
  t("neg", () -> { var n:Null<Int> = null; return -n; }); t("bnot", () -> { var n:Null<Int> = null; return ~n; }); t("not", () -> { var n:Null<Bool> = null; return !n; }); t("negs", () -> { var n:Dynamic = "a"; return -n; }); t("nots", () -> { var n:Dynamic = "a"; return !n; }); t("bnots", () -> { var n:Dynamic = "a"; return ~n; });
  t("n-1", () -> { var n:Null<Int> = null; return n - 1; }); t("n+(-1)", () -> { var n:Null<Int> = null; return n + -1; }); t("n=n+1", () -> { var n:Null<Int> = null; n = n + 1; return n; });
 } }
