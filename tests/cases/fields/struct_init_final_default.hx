@:structInit class Config {
	public final tags:Array<Int> = [2];
	public var level(default, never):Int = 1;
	public var width:Int;
}
class Main {
	static function main() {
		var a:Config = {width: 1, tags: [1], level: 9};
		var b:Config = {width: 2};
		trace(a.tags, a.level, b.tags, b.level);
	}
}
