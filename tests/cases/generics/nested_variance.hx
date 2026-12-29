typedef X = {?x:X};
abstract Y(X) from X to X {}
typedef Tree<T> = {?x:Tree<T>, ?t:T};
abstract Wrapped<T>(Tree<T>) from Tree<T> to Tree<T> {}
abstract List<T>(Array<T>) from Array<T> to Array<T> {}
abstract Same<T>(T) from T to T {}

class Main {
	static function main() {
		var deep = [[[1, 2], [3]], [[4]]];
		var l:List<List<List<Int>>> = deep;
		var back:Array<Array<Array<Int>>> = l;
		back[0][1].push(5);
		trace(deep);
		var o:{x:List<List<Int>>} = {x: ([[1]] : Array<Array<Int>>)};
		var p:{x:Array<Array<Int>>} = o;
		trace(p.x);
		var ys:Array<Y> = ([{x: {}}] : Array<X>);
		trace(ys.length);
		var ws:Array<Wrapped<Int>> = ([{t: 1, x: {t: 2}}] : Array<Tree<Int>>);
		var ts:Array<Tree<Int>> = ws;
		trace(ts[0].x.t);
		var f:{x:Same<Array<Int>>} = ({x: [1, 2]} : {x:Array<Same<Int>>});
		trace(f.x);
	}
}
