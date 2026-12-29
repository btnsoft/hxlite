package eval;

/* The vector the interpreter offers under its own name: haxe.ds.Vector with copying as a method. */
@:runtimeValue abstract Vector<T>(haxe.ds.Vector<T>) {
	public var length(get, never):Int;

	public inline function new(size:Int) this = new haxe.ds.Vector<T>(size);

	@:op([]) inline function at(i:Int):T return this[i];
	@:op([]) inline function put(i:Int, v:T):T return this[i] = v;
	inline function get_length():Int return this.length;
	public function blit<T>(srcPos:Int, dest:Vector<T>, destPos:Int, len:Int):Void haxe.ds.Vector.blit(cast this, srcPos, cast dest, destPos, len);
	public function toArray():Array<T> return this.toArray();
	public static function fromArrayCopy<T>(array:Array<T>):Vector<T> return cast haxe.ds.Vector.fromArrayCopy(array);
	public function copy<T>():Vector<T> return cast this.copy();
	public function join<T>(sep:String):String return this.join(sep);
	public function map<S>(f:T->S):Vector<S> return cast this.map(f);
}
