class Main {
	static inline var VERSION = "v" + 1.5;
	static inline var FLAG = "debug:" + true + null;
	static inline var LABEL = 'w${1.5}h${null}';
	static inline var TURN = 5.5 % 2;
	static inline var SMALL = 1.5 < 2;
	static inline var NONE = "a" == null;
	static inline var DIFFER = true != false;
	static inline var TEXT = Std.string(12);
	static inline var BLOCK = { 5; };
	static function main() {
		trace(VERSION, FLAG, LABEL, TURN, SMALL, NONE, DIFFER, TEXT + 1, BLOCK);
	}
}
