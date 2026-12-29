@:forward.variance abstract Any(Dynamic) from Dynamic {
	@:noCompletion @:to extern inline function __promote<T>():T return this;
	@:noCompletion extern inline function __unify(value:Any):Any return value;
	@:noCompletion @:op(A == B) static function eq(a:Any, b:Any):Bool return (cast a : Dynamic) == (cast b : Dynamic);
	@:noCompletion @:op(A != B) static function neq(a:Any, b:Any):Bool return (cast a : Dynamic) != (cast b : Dynamic);
	@:noCompletion inline function toString():String return Std.string(this);
}
