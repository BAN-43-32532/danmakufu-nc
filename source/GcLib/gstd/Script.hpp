/* ---------------------------------- */
/* 2004..2005 YT、mkm(本体担当ですよ)*/
/* このソースコードは煮るなり焼くなり好きにしろライセンスの元で配布します。*/
/* A-3、A-4に従い、このソースを組み込んだ.exeにはライセンスは適用されません。*/
/* ---------------------------------- */
/* NYSL Version 0.9982 */
/* A. 本ソフトウェアは Everyone'sWare です。このソフトを手にした一人一人が、*/
/*    ご自分の作ったものを扱うのと同じように、自由に利用することが出来ます。*/
/* A-1. フリーウェアです。作者からは使用料等を要求しません。*/
/* A-2. 有料無料や媒体の如何を問わず、自由に転載・再配布できます。*/
/* A-3. いかなる種類の 改変・他プログラムでの利用 を行っても構いません。*/
/* A-4. 変更したものや部分的に使用したものは、あなたのものになります。*/
/*      公開する場合は、あなたの名前の下で行って下さい。*/
/* B. このソフトを利用することによって生じた損害等について、作者は */
/*    責任を負わないものとします。各自の責任においてご利用下さい。*/
/* C. 著作者人格権は ○○○○ に帰属します。著作権は放棄します。*/
/* D. 以上の３項は、ソース・実行バイナリの双方に適用されます。 */
/* ---------------------------------- */

#ifndef __SCRIPT_H__
#define __SCRIPT_H__
import dnc.engine.world;
import dnc.engine.script;
import dnc.engine.script.bind;
import dnc.engine.native;
import dnc.engine.script.vm;
namespace gstd {

using type_data=::engine::script::TypeData;
using value=::engine::script::ScriptValue;
using function=::engine::script::NativeFunction;
using script_type_manager=::engine::script::TypeRegistry;
using script_machine=::engine::script::VirtualMachine;
using ::engine::script::callback;
using ::engine::script::LiteralBinding;
using ::engine::script::Leaf;
using ::engine::script::real_descriptor;
using ::engine::script::char_descriptor;
using ::engine::script::bool_descriptor;
using ::engine::script::to_mbcs;
using ::engine::script::to_wide;
using ::engine::script::NumericBinding;

double object_leaf(NumericBinding,void*,double const*,::engine::world::SlotGuard* guard=nullptr,unsigned tag=0);

double evaluate(NumericBinding id, double x, double y);


auto script_hooks() noexcept -> ::engine::script::VmRuntimeHooks;

class script_engine : public ::engine::script::CompiledScript {
public:
  class Installation : public CompiledScript::Installation {
  public:
    explicit Installation(::engine::script::Runtime& runtime): CompiledScript::Installation(runtime,script_hooks()) {}
  };
  script_engine(script_type_manager* types,std::string const& source,int count,function const* functions,
                ::engine::script::DialectProfile profile={}):CompiledScript(script_hooks()){
    (void)compile(*types,source,{functions,static_cast<std::size_t>(count)},{},profile);
  }
  script_engine(script_type_manager* types,std::vector<char> const& source,int count,function const* functions,
                ::engine::script::Cache cache={},::engine::script::DialectProfile profile={}):CompiledScript(script_hooks()){
    (void)compile(*types,source,{functions,static_cast<std::size_t>(count)},std::move(cache),profile);
    need_source=CompiledScript::need_source();
  }
  bool need_source{};
};

} // namespace gstd
#endif
