% ohdoc.cls -- šablona technické dokumentace (Ondřej Hlaváček)
% Použití:
%   \documentclass{ohdoc}            % XeLaTeX / LuaLaTeX
%   \doclogo{logo_OH_blue.pdf}       % logo v hlavičce a na titulní straně (lze jiné, např. Suchomel Plasty)
%   \doccolor{0B3D6E}                % hlavní barva (HEX)
%   \doctitle{...} \docsubtitle{...} \docnote{...}
%   \docauthor{...} \docorg{...} \docnumber{...} \docversion{...} \docdate{...}
%   \doccover{obrazek.png}           % volitelný obrázek na titulní straně
%   \makedoctitle                     % titulní strana + obsah
\NeedsTeXFormat{LaTeX2e}
\ProvidesClass{ohdoc}[2026/12/03 OH technicka dokumentace]
\LoadClass[10pt,a4paper]{article}

\RequirePackage[czech]{babel}
\RequirePackage{fontspec}
\IfFontExistsTF{Segoe UI}{\setmainfont{Segoe UI}}{}
\RequirePackage[a4paper,top=26mm,bottom=22mm,left=20mm,right=20mm,headheight=14mm,headsep=6mm]{geometry}
\RequirePackage{graphicx,xcolor,enumitem,tabularx,booktabs,longtable,float,caption,titlesec,fancyhdr,lastpage}
\RequirePackage[hidelinks]{hyperref}

% ---------- metadata ----------
\def\@doclogo{}      \def\doclogo#1{\def\@doclogo{#1}}
\def\@doctitle{}     \def\doctitle#1{\def\@doctitle{#1}\title{#1}}
\def\@docshort{}     \def\docshort#1{\def\@docshort{#1}}
\def\@docsubtitle{}  \def\docsubtitle#1{\def\@docsubtitle{#1}}
\def\@docnote{}      \def\docnote#1{\def\@docnote{#1}}
\def\@docauthor{}    \def\docauthor#1{\def\@docauthor{#1}\author{#1}}
\def\@docorg{}       \def\docorg#1{\def\@docorg{#1}}
\def\@docnumber{--}  \def\docnumber#1{\def\@docnumber{#1}}
\def\@docversion{1.0}\def\docversion#1{\def\@docversion{#1}}
\def\@docdate{\today}\def\docdate#1{\def\@docdate{#1}}
\def\@doccover{}     \def\doccover#1{\def\@doccover{#1}}
\definecolor{docmain}{HTML}{0B3D6E}
\newcommand{\doccolor}[1]{\definecolor{docmain}{HTML}{#1}}

% ---------- vzhled ----------
\titleformat{\section}{\color{docmain}\Large\bfseries}{\thesection}{0.6em}{}[{\color{docmain}\titlerule[0.6pt]}]
\titleformat{\subsection}{\color{docmain}\large\bfseries}{\thesubsection}{0.6em}{}
\captionsetup{font=small,labelfont={bf,color=docmain}}
\setlist{itemsep=1pt,topsep=3pt}
\renewcommand{\arraystretch}{1.15}
\newcommand{\lnk}[2]{\href{#1}{\color{docmain}\underline{#2}}}

% ---------- hlavička / pata ----------
\pagestyle{fancy}\fancyhf{}
\renewcommand{\headrulewidth}{0.6pt}
\renewcommand{\headrule}{{\color{docmain}\hrule height\headrulewidth width\headwidth}}
\fancyhead[L]{\ifx\@doclogo\@empty\else\raisebox{-0.35\height}{\includegraphics[height=10mm]{\@doclogo}}\hspace{3mm}\fi
  \parbox[b]{120mm}{\small\bfseries\color{docmain}\ifx\@docshort\@empty\@doctitle\else\@docshort\fi\\[-1pt]
  \footnotesize\normalfont\color{gray}\@docorg}}
\fancyhead[R]{\footnotesize\color{gray}Dok.\,č.~\@docnumber\\verze \@docversion}
\fancyfoot[L]{\footnotesize\color{gray}\@docauthor}
\fancyfoot[C]{\footnotesize\color{gray}\@docdate}
\fancyfoot[R]{\footnotesize\color{gray}strana \thepage\,/\,\pageref{LastPage}}

% ---------- titulní strana ----------
\newcommand{\makedoctitle}{%
\begin{titlepage}\setlength{\parindent}{0pt}
\ifx\@doclogo\@empty\else\noindent\includegraphics[height=22mm]{\@doclogo}\par\fi
\vspace*{18mm}
{\color{docmain}\fontsize{26}{31}\selectfont\bfseries\@doctitle\par}\vspace{5mm}
{\large\@docsubtitle\par}\vspace{3mm}
\ifx\@docnote\@empty\else{\color{docmain}\bfseries\@docnote\par}\fi
\vspace{8mm}
\ifx\@doccover\@empty\else\begin{center}\includegraphics[width=0.8\linewidth,height=95mm,keepaspectratio]{\@doccover}\end{center}\fi
\vfill
{\color{docmain}\rule{\linewidth}{0.8pt}}\par\vspace{2mm}
\begin{tabularx}{\linewidth}{@{}lX lr@{}}
Autor: & \@docauthor & Číslo dokumentu: & \@docnumber\\
\ifx\@docorg\@empty\else Organizace:\fi & \@docorg & Verze: & \@docversion\\
 & & Datum: & \@docdate\\
\end{tabularx}
\end{titlepage}
\tableofcontents\newpage}

% ---------- pomůcky ----------
% Tabulka parametrů:  \begin{paramtable}{Popisek} Klíč & hodnota\\ ... \end{paramtable}
\newenvironment{paramtable}[1]{\def\@ptcap{#1}\begin{table}[H]\centering\small\begin{tabular}{@{}>{\color{docmain}\bfseries}l p{0.62\linewidth}@{}}\toprule}
 {\\\bottomrule\end{tabular}\caption{\@ptcap}\end{table}}
% Výkres v měřítku 1:1:  \drawing11{soubor.pdf}{Popisek}
\newcommand{\drawingOneToOne}[2]{\begin{figure}[H]\centering\fbox{\includegraphics[scale=1]{#1}}\caption{#2 -- měřítko 1:1}\end{figure}}
\endinput
