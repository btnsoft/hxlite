package haxe.io;

/* What Bytes.getData gives: the same block, read and written with brackets. */
@:forward
private abstract BytesAsData(Bytes) from Bytes to Bytes {
	@:arrayAccess public inline function get(i:Int):Int return this.get(i);
	@:arrayAccess public inline function set(i:Int, v:Int):Int {
		this.set(i, v);
		return v;
	}
}
typedef BytesData = BytesAsData;
