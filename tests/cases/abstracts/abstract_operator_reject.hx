abstract P<T>(Array<T>) from Array<T> {
	public function map<R>(f:T->R):P<R> return this.map(f);
	@:op(A >> B) static function right<A, B>(a:P<A>, b:P<B>):P<B> return b;
	public function many():P<Array<T>> return [this];
	public function sepBy<S>(sep:P<S>):P<Array<T>> { var p:P<T> = this; return (sep >> p).many(); }
}
class Main { static function main() { trace(([1]:P<Int>).sepBy(["a"])); } }
