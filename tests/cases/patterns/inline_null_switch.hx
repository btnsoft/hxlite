enum V { N(f:Float); S(s:String); E; }
class Main { static var st:Array<V> = []; static function p0():V return st.pop(); static inline function p1():V return st.pop(); static inline function p2():V return null; static inline function p3():V { return p0(); } static inline function p4() return st.pop(); static var nn:V = null;
static function t(n:Int, f:()->Dynamic) try trace(n, f()) catch (e:Dynamic) trace(n, "EXC " + e);
static function main() {
t(1, () -> switch p0() { case N(x): 1; case _: 9; });
t(2, () -> switch p1() { case N(x): 1; case _: 9; });
t(3, () -> switch p2() { case N(x): 1; case _: 9; });
t(4, () -> switch p3() { case N(x): 1; case _: 9; });
t(5, () -> switch p4() { case N(x): 1; case _: 9; });
t(6, () -> switch nn { case N(x): 1; case _: 9; });
t(7, () -> switch st.pop() { case N(x): 1; case _: 9; });
t(8, () -> { var v:V = st.pop(); switch v { case N(x): 1; case _: 9; } });
t(9, () -> { var v = p1(); switch v { case N(x): 1; case _: 9; } });
t(10, () -> switch [p1(), p1()] { case [N(x), N(y)]: 1; case _: 9; });
t(11, () -> switch [p0(), p0()] { case [N(x), N(y)]: 1; case _: 9; });
t(12, () -> switch [nn, nn] { case [N(x), N(y)]: 1; case _: 9; });
t(13, () -> switch p1() { case E: 1; case _: 9; });
t(14, () -> switch p0() { case E: 1; case _: 9; });
t(15, () -> switch p1() { case N(x): 1; case S(s): 2; case E: 3; });
t(16, () -> switch (p1()) { case N(x): 1; case _: 9; });
t(17, () -> switch {v: p1()} { case {v: N(x)}: 1; case _: 9; });
t(18, () -> switch p1() { case null: 5; case N(x): 1; case _: 9; });
t(19, () -> switch (st[7]) { case N(x): 1; case _: 9; });
t(20, () -> switch ((st.pop() : V)) { case N(x): 1; case _: 9; });
t(21, () -> switch cast(st.pop(), V) { case N(x): 1; case _: 9; });
} }
