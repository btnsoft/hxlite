class Main {
  static function main() {
    var a:G<2, Int> = {v0:1, v1:2};
    trace(a);
    var b:GT<Int> = 3; trace(b);
  }
}
@:genericBuild(M.b()) class G<@:const N, T> {}
@:genericBuild(M.b()) typedef GT<T> = {}
