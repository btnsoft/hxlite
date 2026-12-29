class Main {
	macro static function capture(e) {
		return switch e {
			case macro @:markup $v{(s:String)}: macro $v{s};
			case _: throw "Expected markup";
		}
	}

	static function main() {
		trace(capture(<node enabled={3 > 1} />));
		trace(capture(<>text /> still inside</>));
		trace(capture(<><a/><>nested</></>));
	}
}
