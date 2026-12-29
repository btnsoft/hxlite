class Main {
	static function main() {
		var o:{x:Int} = {x: 1};
		trace(o?.x);
		o?.x?.foo;
	}
}
