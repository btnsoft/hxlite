import haxe.ds.Option;
enum E { A; B(x:Int); }
enum abstract N(Int) { var X = 1; }
abstract W(E) from E to E {}
@:forward abstract F(E) from E {}
typedef T = E;
class Main {
  static function p<Q:EnumValue>(q:Q) return q.getName() + q.getIndex() + q.getParameters() + q.equals(q);
  static function n(q:Null<E>) return q == null ? "null" : q.getName();
  static function main() {
    var e:E = B(3), w:W = A, f:F = B(4), t:T = A, v:EnumValue = e;
    trace(e.getName(), e.getIndex(), e.getParameters(), e.equals(B(3)));
    trace(w.getName(), t.getName(), v.getName(), v.getIndex());
    trace(f.getName(), f.getParameters());
    trace(E.getName(), E.createByName("B", [7]), E.createByIndex(0), E.createAll(), E.getConstructors());
    trace(p(e), n(null), n(A), Some(1).getName(), (None:Option<Int>).equals(None));
    var k:Enum<E> = E; trace(k.getName(), k.createAll());
    var fn = e.getName; trace(fn());
    trace(e.match(B(_)));
  }
}
