@:autoBuild(Tag.add("one")) interface One {}
@:autoBuild(Tag.add("two")) interface Two {}
@:autoBuild(Tag.add("three")) interface Three extends One {}
@:autoBuild(Tag.add("parent1")) @:autoBuild(Tag.add("parent2")) class Parent {}
@:build(Tag.add("own")) class A implements One implements Two { public static function order() return "."; }
@:build(Tag.add("own1")) @:build(Tag.add("own2")) class B extends Parent implements Two { public static function order() return "."; }
class C implements Three implements Two { public static function order() return "."; }

class Main {
	static function main() {
		Sys.println(A.order());
		Sys.println(B.order());
		Sys.println(C.order());
	}
}
