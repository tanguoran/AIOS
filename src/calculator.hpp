#pragma once
// Pure, bounded arithmetic. There is no script evaluation, substitution,
// shell, file access or network in the calculator.
#include "personal_data.hpp"
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace aios::personal::math {
class Parser {
    const string& text;
    size_t pos=0;
    int depth=0;
    const char* error=nullptr;
    void space(){while(pos<text.size()&&text[pos]==' ')++pos;}
    bool take(char c){space();if(pos==text.size()||text[pos]!=c)return false;++pos;return true;}
    double fail(const char* code="invalid_expression"){if(!error)error=code;return 0;}
    double finite(double n){return std::isfinite(n)?n:fail("math_domain");}
    double primary(){
        if(take('(')){
            double v=sum();
            return take(')')?v:fail();
        }
        if(pos==text.size())return fail();
        if(text[pos]>='a'&&text[pos]<='z'){
            size_t first=pos;
            while(pos<text.size()&&text[pos]>='a'&&text[pos]<='z')++pos;
            auto name=text.substr(first,pos-first);
            if(name=="pi")return std::acos(-1.);
            if(name=="e")return std::exp(1.);
            if(!take('('))return fail();
            double x=sum();
            if(!take(')'))return fail();
            if(name=="sin")return finite(std::sin(x));
            if(name=="cos")return finite(std::cos(x));
            if(name=="tan")return finite(std::tan(x));
            if(name=="sqrt")return finite(std::sqrt(x));
            if(name=="abs")return std::abs(x);
            if(name=="ln")return finite(std::log(x));
            if(name=="log")return finite(std::log10(x));
            if(name=="exp")return finite(std::exp(x));
            if(name=="floor")return std::floor(x);
            if(name=="ceil")return std::ceil(x);
            if(name=="round")return std::round(x);
            return fail();
        }
        const size_t first=pos;
        auto digits=[&](){while(pos<text.size()&&text[pos]>='0'&&text[pos]<='9')++pos;};
        digits();
        if(pos<text.size()&&text[pos]=='.'){++pos;digits();}
        if(first==pos||text.substr(first,pos-first)==".")return fail();
        if(pos<text.size()&&(text[pos]=='E'||text[pos]=='e')){
            ++pos;
            if(pos<text.size()&&(text[pos]=='+'||text[pos]=='-'))++pos;
            size_t exponent=pos;digits();if(pos==exponent)return fail();
        }
        const auto token=text.substr(first,pos-first);
        char* end=nullptr;
        errno=0;
        const auto v=std::strtod(token.c_str(),&end);
        if(errno==ERANGE||end!=token.c_str()+token.size())return fail("number_range");
        return finite(v);
    }
    double factor(){
        if(++depth>24){--depth;return fail("expression_depth");}
        double x;
        if(take('-'))x=-factor();
        else if(take('+'))x=factor();
        else{
            x=primary();
            if(!error&&take('%'))x/=100.;
            if(!error&&take('^'))x=finite(std::pow(x,factor()));
        }
        --depth;
        return x;
    }
    double term(){
        double x=factor();
        while(!error){
            if(take('*'))x=finite(x*factor());
            else if(take('/')){
                auto y=factor();
                if(y==0)return fail("division_by_zero");
                x=finite(x/y);
            }else break;
        }
        return x;
    }
    double sum(){
        double x=term();
        while(!error){
            if(take('+'))x=finite(x+term());
            else if(take('-'))x=finite(x-term());
            else break;
        }
        return x;
    }
public:
    explicit Parser(const string& s):text(s){}
    string evaluate(double& result){
        if(text.size()>256||text.empty())return "invalid_expression";
        result=sum();space();
        return error?error:pos!=text.size()?"invalid_expression":"";
    }
};
struct Unit { std::string_view name,dimension;double scale,base=0; };
inline constexpr Unit units[]={
    {"mm","length",.001},{"cm","length",.01},{"m","length",1},{"km","length",1000},
    {"in","length",.0254},{"ft","length",.3048},{"yd","length",.9144},{"mi","length",1609.344},
    {"mm2","area",1e-6},{"cm2","area",.0001},{"m2","area",1},{"ha","area",10000},
    {"km2","area",1e6},{"ft2","area",.09290304},{"acre","area",4046.8564224},
    {"mg","mass",1e-6},{"g","mass",.001},{"kg","mass",1},{"t","mass",1000},
    {"oz","mass",.028349523125},{"lb","mass",.45359237},
    {"mL","volume",.001},{"L","volume",1},{"m3","volume",1000},{"gal_us","volume",3.785411784},
    {"cup_us","volume",.2365882365},{"tsp_us","volume",.00492892159375},{"tbsp_us","volume",.01478676478125},
    {"ms","time",.001},{"s","time",1},{"min","time",60},{"h","time",3600},{"day","time",86400},
    {"C","temperature",1,273.15},{"F","temperature",5./9.,459.67*5./9.},{"K","temperature",1},
    {"m/s","speed",1},{"km/h","speed",1/3.6},{"mph","speed",.44704},{"kn","speed",1852./3600},
    {"B","data",1},{"kB","data",1e3},{"MB","data",1e6},{"GB","data",1e9},{"TB","data",1e12},
    {"KiB","data",1024},{"MiB","data",1048576},{"GiB","data",1073741824},{"TiB","data",1099511627776.},
    {"J","energy",1},{"kJ","energy",1000},{"kcal","energy",4184},{"Wh","energy",3600},{"kWh","energy",3.6e6},
    {"Pa","pressure",1},{"kPa","pressure",1000},{"bar","pressure",1e5},{"atm","pressure",101325},
    {"rad","angle",1},{"deg","angle",3.14159265358979323846/180}
};
inline string convert(double& n,std::string_view from,std::string_view to){
    const Unit *a=nullptr,*b=nullptr;
    for(const auto& unit:units){
        if(unit.name==from)a=&unit;
        if(unit.name==to)b=&unit;
    }
    if(!a||!b)return "unknown_unit";
    if(a->dimension!=b->dimension)return "incompatible_units";
    double base=n*a->scale+a->base;
    if(a->dimension=="temperature"&&base<-1e-9)return "below_absolute_zero";
    n=(base-b->base)/b->scale;
    if(a->dimension=="temperature"&&std::abs(n)<1e-12)n=0;
    return std::isfinite(n)?"":"number_range";
}
inline string format(double n){
    char out[48];
    std::snprintf(out,sizeof(out),"%.13g",n==0?0.:n);
    return out;
}
// A key is one typed local operation. The stored expression is the only
// editable state. A view never submits a proposed result or runs code.
inline string press(string& expression,bool& total,const string& key){
    if(!calculatorKey(key))return "invalid_calculator_key";
    string s=expression;
    auto isNumber=[](char c){return c>='0'&&c<='9';};
    auto op=[](char c){return c=='+'||c=='-'||c=='*'||c=='/'||c=='^';};
    const bool binary=key.size()==1&&op(key[0]);
    if(total&&(isNumber(key[0])||key=="."||key=="("||key=="pi"))s.clear();
    bool done=false;
    if(key=="clear")s.clear();
    else if(key=="backspace"){
        // A typed editor can contain a multi-byte, unfinished expression.
        if(!s.empty()){
            size_t i=s.size()-1;
            while(i&&(unsigned(s[i])&192u)==128u)--i;
            s.resize(i);
        }
    }else{
        while(!s.empty()&&s.back()==' ')s.pop_back();
        const char tail=s.empty()?0:s.back();
        const bool end=isNumber(tail)||tail=='.'||tail=='%'||tail==')'||tail=='i'||tail=='e';
        if(key=="="){
            if(s.empty())s="0";
            double result=0;
            if(auto error=Parser(s).evaluate(result);!error.empty())return error;
            s=format(result);
            done=true;
        }else if(key=="sign"){
            // Toggle the last complete operand, including grouped input.
            size_t i=s.size();
            if(i&&s[i-1]=='%')--i;
            if(i&&s[i-1]==')'){
                int depth=1;
                --i;
                while(i&&depth){
                    --i;
                    depth+=(s[i]=='(')-(s[i]==')');
                }
                if(depth)return "invalid_expression";
                while(i&&s[i-1]>='a'&&s[i-1]<='z')--i;
            }else{
                while(i&&(isNumber(s[i-1])||s[i-1]=='.'))--i;
                size_t exp=i;
                if(exp&&(s[exp-1]=='-'||s[exp-1]=='+'))--exp;
                if(exp>1&&(s[exp-1]=='e'||s[exp-1]=='E')&&isNumber(s[exp-2])){
                    i=exp-1;
                    while(i&&(isNumber(s[i-1])||s[i-1]=='.'))--i;
                }else if(i>=2&&s.compare(i-2,2,"pi")==0)i-=2;
                else if(i&&s[i-1]=='e')--i;
            }
            if(i&&s[i-1]=='-'&&(i==1||s[i-2]=='('||op(s[i-2])))s.erase(i-1,1);
            else s.insert(i,"-");
            done=total;
        }else if(binary){
            if(!tail||tail=='('){
                if(key!="-")return "missing_operand";
            }else if(op(tail)){
                const bool unary=tail=='-'&&(s.size()==1||s[s.size()-2]=='('||op(s[s.size()-2]));
                if(unary)return "missing_operand";
                if(key!="-"||tail=='+'||tail=='-')s.pop_back();
            }
            s+=key;
        }else if(key=="."){
            auto i=s.size();
            while(i&&isNumber(s[i-1]))--i;
            if(i&&s[i-1]=='.')return "duplicate_decimal";
            if(!isNumber(tail)){
                if(end)s+='*';
                s+='0';
            }
            s+='.';
        }else if(key==")"){
            if(!end||std::count(s.begin(),s.end(),'(')<=std::count(s.begin(),s.end(),')'))return "invalid_parenthesis";
            s+=key;
        }else if(key=="%"){
            if(!end||tail=='%')return "missing_operand";
            s+=key;
        }else if(key=="square"){
            if(!end)return "missing_operand";
            s="("+s+")^2";
        }else if(isNumber(key[0])){
            if(tail==')'||tail=='%'||tail=='i')s+='*';
            if(s=="0")s.clear();
            if(s=="-0")s="-";
            s+=key;
        }else if(key=="pi"||key=="("){
            if(end)s+='*';
            s+=key;
        }else if(end)s=key+"("+s+")";
        else s+=key+"(";
    }
    if(s.size()>256)return "number_range";
    expression=std::move(s);
    total=done;
    return {};
}
inline Json calculate(const Json& args){
    if(!only(args,{"op","expression","from","to"})||!args.contains("expression")||
       !expressionText(args.at("expression"))||!strings(args,{"from","to"})||
       args.contains("from")!=args.contains("to"))return {{"ok",false},{"error","invalid_expression"}};
    double n;
    auto issue=Parser(args.at("expression").get_ref<const string&>()).evaluate(n);
    if(issue.empty()&&args.contains("from"))
        issue=convert(n,args.at("from").get_ref<const string&>(),args.at("to").get_ref<const string&>());
    if(!issue.empty())return {{"ok",false},{"error",issue}};
    Json out={{"ok",true},{"result",n},{"display",format(n)}};
    if(args.contains("to"))out["unit"]=args.at("to");
    return out;
}
} // namespace aios::personal::math
