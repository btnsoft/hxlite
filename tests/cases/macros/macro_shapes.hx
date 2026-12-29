@:genericBuild(M.b()) class G<@:const N> {}
enum abstract E(Int) { var X; }
abstract B(Int) { public function new(i) this = i; public function f() return 1; }
abstract N(Int) {}
@:forward abstract W(Int) from Int { @:op(a + b) static function p(a:W, b:W):W; }
@:coreType abstract D {}
class Main { static function main() {
	var a:G<2> = 1; var b:G<"xy"> = 1; var c:G<1.5> = 1; var d:G<[1, 2]> = 1; var e:G<true> = 1; var f:G<-1> = 1;
	trace(M.i()); trace(M.v());
	trace(M.n(x -> x), M.n((x:Int) -> null), M.n([]), M.n(null), M.n({a: null}), M.n(new Array<Array<Int>>()));
} }
