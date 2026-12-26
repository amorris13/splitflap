/*
   Copyright 2021 Scott Bezek and the splitflap contributors

   Licensed under the Apache License, Version 2.0 (the "License");
   you may not use this file except in compliance with the License.
   You may obtain a copy of the License at

       http://www.apache.org/licenses/LICENSE-2.0

   Unless required by applicable law or agreed to in writing, software
   distributed under the License is distributed on an "AS IS" BASIS,
   WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
   See the License for the specific language governing permissions and
   limitations under the License.
*/
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef ARDUINO
#include <pgmspace.h>
#else
#ifndef PROGMEM
#define PROGMEM
#endif
#ifndef memcpy_P
#define memcpy_P memcpy
#endif
#endif

struct SantaStop {
    uint32_t offset_seconds;  // offset from Dec 24 12:00:00 UTC
    uint16_t duration_seconds;
    char message[7];  // 6 chars + NUL
};

static const size_t SANTA_STOP_COUNT = 360;
static const SantaStop SANTA_STOPS[SANTA_STOP_COUNT] PROGMEM = {
    {0, 240, "GIS NZ"}, {240, 240, "NAN FJ"}, {480, 240, "WLG NZ"},
    {720, 240, "AKL NZ"}, {960, 240, "CHC NZ"}, {1200, 240, "DUD NZ"},
    {1440, 240, "ZQN NZ"}, {1680, 240, "NLK NF"}, {1920, 240, "NOU NC"},
    {2160, 240, "HIR SB"}, {2400, 240, "LDH AU"}, {2640, 240, "OOL AU"},
    {2880, 240, "BNE AU"}, {3120, 240, "MCY AU"}, {3360, 240, "NTL AU"},
    {3600, 240, "SYD AU"}, {3840, 240, "CBR AU"}, {4080, 240, "HTI AU"},
    {4320, 240, "HBA AU"}, {4560, 240, "CNS AU"}, {4800, 240, "MEL AU"},
    {5040, 240, "GUM US"}, {5280, 240, "AVV AU"}, {5520, 240, "CTS JP"},
    {5760, 240, "SDJ JP"}, {6000, 240, "NRT JP"}, {6240, 240, "HND JP"},
    {6480, 240, "ADL AU"}, {6720, 240, "NGO JP"}, {6960, 240, "ITM JP"},
    {7200, 240, "KIX JP"}, {7440, 240, "UKB JP"}, {7680, 240, "VVO RU"},
    {7920, 240, "AYQ AU"}, {8160, 240, "KMJ JP"}, {8400, 240, "KOJ JP"},
    {8640, 240, "FUK JP"}, {8880, 240, "OKA JP"}, {9120, 240, "GMP KR"},
    {9360, 240, "CJU KR"}, {9600, 240, "ICN KR"}, {9840, 240, "HRB CN"},
    {10080, 240, "CGQ CN"}, {10320, 240, "CEB PH"}, {10560, 240, "SHE CN"},
    {10800, 240, "PVG CN"}, {11040, 240, "TSA TW"}, {11280, 240, "DLC CN"},
    {11520, 240, "SHA CN"}, {11760, 240, "TPE TW"}, {12000, 240, "MNL PH"},
    {12240, 240, "HGH CN"}, {12480, 240, "TAO CN"}, {12720, 240, "KHH TW"},
    {12960, 240, "UPG ID"}, {13200, 240, "NKG CN"}, {13440, 240, "PPS PH"},
    {13680, 240, "XMN CN"}, {13920, 240, "TSN CN"}, {14160, 240, "PEK CN"},
    {14400, 240, "PKX CN"}, {14640, 240, "BKI MY"}, {14880, 240, "PER AU"},
    {15120, 240, "DPS ID"}, {15360, 240, "WUH CN"}, {15600, 240, "HKG CN"},
    {15840, 240, "CGO CN"}, {16080, 240, "SZX CN"}, {16320, 240, "MFM MO"},
    {16560, 240, "CAN CN"}, {16800, 240, "CSX CN"}, {17040, 240, "SUB ID"},
    {17280, 240, "TYN CN"}, {17520, 240, "HAK CN"}, {17760, 240, "SYX CN"},
    {18000, 240, "DAD VN"}, {18240, 240, "SGN VN"}, {18240, 240, "CGK ID"},
    {18720, 240, "HAN VN"}, {18960, 240, "PNH KH"}, {19200, 240, "TFU CN"},
    {19440, 240, "SIN SG"}, {19680, 240, "JHB MY"}, {19920, 240, "KMG CN"},
    {20160, 240, "KUL MY"}, {20400, 240, "BKK TH"}, {20640, 240, "DMK TH"},
    {20880, 240, "PEN MY"}, {21120, 240, "KNO ID"}, {21360, 240, "HKT TH"},
    {21600, 240, "RGN MM"}, {21840, 240, "DAC BD"}, {22080, 240, "CCU IN"},
    {22320, 240, "KTM NP"}, {22560, 240, "MAA IN"}, {22800, 240, "HYD IN"},
    {23040, 240, "BLR IN"}, {23280, 240, "DEL IN"}, {23520, 240, "ALA KZ"},
    {23760, 240, "COK IN"}, {24000, 240, "GOI IN"}, {24240, 240, "MLE MV"},
    {24480, 240, "GAN MV"}, {24720, 240, "BOM IN"}, {24960, 240, "ISB PK"},
    {25200, 240, "AMD IN"}, {25440, 240, "NQZ KZ"}, {25680, 240, "TAS UZ"},
    {25920, 240, "KHI PK"}, {26160, 240, "MCT OM"}, {26400, 240, "MRU MU"},
    {26640, 240, "SHJ AE"}, {26880, 240, "RUN RE"}, {27120, 240, "DXB AE"},
    {27360, 240, "SEZ SC"}, {27600, 240, "DWC AE"}, {27840, 240, "AUH AE"},
    {28080, 240, "DOH QA"}, {28320, 240, "THR IR"}, {28560, 240, "IKA IR"},
    {28800, 240, "BAH BH"}, {29040, 240, "GYD AZ"}, {29280, 240, "DMM SA"},
    {29520, 240, "KWI KW"}, {29760, 240, "TNR MG"}, {30000, 240, "RUH SA"},
    {30240, 240, "TBS GE"}, {30480, 240, "EVN AM"}, {30720, 240, "BGW IQ"},
    {30960, 240, "AER RU"}, {31200, 240, "MED SA"}, {31440, 240, "JED SA"},
    {31680, 240, "ADD ET"}, {31920, 240, "DME RU"}, {32160, 240, "SVO RU"},
    {32400, 240, "NBO KE"}, {32640, 240, "AMM JO"}, {32880, 240, "BEY LB"},
    {33120, 240, "TLV IL"}, {33360, 240, "LCA CY"}, {33600, 240, "ESB TR"},
    {33840, 240, "PFO CY"}, {34080, 240, "CAI EG"}, {34320, 240, "DUR ZA"},
    {34560, 240, "KBP UA"}, {34800, 240, "AYT TR"}, {35040, 240, "LED RU"},
    {35280, 240, "SAW TR"}, {35520, 240, "DLM TR"}, {35760, 240, "IST TR"},
    {36000, 240, "JNB ZA"}, {36240, 240, "RHO GR"}, {36480, 240, "OTP RO"},
    {36720, 240, "VNO LT"}, {36960, 240, "HER GR"}, {37200, 240, "HEL FI"},
    {37440, 240, "TLL EE"}, {37680, 240, "RIX LV"}, {37920, 240, "ATH GR"},
    {38160, 240, "SOF BG"}, {38400, 240, "SKG GR"}, {38640, 240, "WAW PL"},
    {38880, 240, "BEG RS"}, {39120, 240, "KRK PL"}, {39360, 240, "BUD HU"},
    {39600, 240, "TOS NO"}, {39840, 240, "CPT ZA"}, {40080, 240, "DBV HR"},
    {40320, 240, "ARN SE"}, {40560, 240, "VIE AT"}, {40800, 240, "SPU HR"},
    {41040, 240, "ZAG HR"}, {41280, 240, "CTA IT"}, {41520, 240, "MLA MT"},
    {41760, 240, "NAP IT"}, {42000, 240, "PRG CZ"}, {42240, 240, "BER DE"},
    {42480, 240, "CPH DK"}, {42720, 240, "CIA IT"}, {42960, 240, "VCE IT"},
    {43200, 240, "GOT SE"}, {43440, 240, "FCO IT"}, {43680, 240, "MUC DE"},
    {43920, 240, "BLQ IT"}, {44160, 240, "OSL NO"}, {44400, 240, "NUE DE"},
    {44640, 240, "PSA IT"}, {44880, 240, "TUN TN"}, {45120, 240, "HAM DE"},
    {45360, 240, "HAJ DE"}, {45600, 240, "LIN IT"}, {45840, 240, "STR DE"},
    {46080, 240, "BLL DK"}, {46320, 240, "MXP IT"}, {46560, 240, "FRA DE"},
    {46800, 240, "ZRH CH"}, {47040, 240, "TRN IT"}, {47280, 240, "BSL CH"},
    {47520, 240, "NCE FR"}, {47760, 240, "CGN DE"}, {48000, 240, "DUS DE"},
    {48240, 240, "LUX LU"}, {48480, 240, "GVA CH"}, {48720, 240, "EIN NL"},
    {48960, 240, "BGO NO"}, {49200, 240, "MRS FR"}, {49440, 240, "LYS FR"},
    {49680, 240, "AMS NL"}, {49920, 240, "BRU BE"}, {50160, 240, "LOS NG"},
    {50400, 240, "ALG DZ"}, {50640, 240, "PMI ES"}, {50880, 240, "CDG FR"},
    {51120, 240, "ORY FR"}, {51360, 240, "BVA FR"}, {51600, 240, "BCN ES"},
    {51840, 240, "IBZ ES"}, {52080, 240, "TLS FR"}, {52320, 240, "STN GB"},
    {52560, 240, "LCY GB"}, {52800, 240, "ACC GH"}, {53040, 240, "LGW GB"},
    {53280, 240, "LTN GB"}, {53520, 240, "LHR GB"}, {53760, 240, "VLC ES"},
    {54000, 240, "ALC ES"}, {54240, 240, "BOD FR"}, {54480, 240, "NTE FR"},
    {54720, 240, "BHX GB"}, {54960, 240, "MAN GB"}, {55200, 240, "BRS GB"},
    {55440, 240, "BIO ES"}, {55680, 240, "EDI GB"}, {55920, 240, "MAD ES"},
    {56160, 240, "GLA GB"}, {56400, 240, "AGP ES"}, {56640, 240, "SVQ ES"},
    {56880, 240, "BFS GB"}, {57120, 240, "DUB IE"}, {57360, 240, "CMN MA"},
    {57600, 240, "FAO PT"}, {57840, 240, "RAK MA"}, {58080, 240, "OPO PT"},
    {58320, 240, "SNN IE"}, {58560, 240, "LIS PT"}, {58800, 240, "ACE ES"},
    {59040, 240, "FUE ES"}, {59280, 240, "LPA ES"}, {59520, 240, "TFS ES"},
    {59760, 240, "FNC PT"}, {60000, 240, "DSS SN"}, {60240, 240, "AEY IS"},
    {60480, 240, "KEF IS"}, {60720, 240, "PDL PT"}, {60960, 240, "REC BR"},
    {61200, 240, "SSA BR"}, {61440, 240, "FOR BR"}, {61680, 240, "SDU BR"},
    {61920, 240, "GIG BR"}, {62160, 240, "CNF BR"}, {62400, 240, "GRU BR"},
    {62640, 240, "CGH BR"}, {62880, 240, "VCP BR"}, {63120, 240, "BSB BR"},
    {63360, 240, "SFJ GL"}, {63600, 240, "POA BR"}, {63840, 240, "YYT CA"},
    {64080, 240, "MVD UY"}, {64320, 240, "AEP AR"}, {64560, 240, "EZE AR"},
    {64800, 240, "YHZ CA"}, {65040, 240, "SJU PR"}, {65280, 240, "PUJ DO"},
    {65520, 240, "SDQ DO"}, {65760, 240, "SCL CL"}, {66000, 240, "BOS US"},
    {66240, 240, "BDL US"}, {66480, 240, "YUL CA"}, {66720, 240, "JFK US"},
    {66960, 240, "LGA US"}, {67200, 240, "BOG CO"}, {67440, 240, "EWR US"},
    {67680, 240, "PHL US"}, {67920, 240, "MDE CO"}, {68160, 240, "YOW CA"},
    {68400, 240, "BWI US"}, {68640, 240, "DCA US"}, {68880, 240, "LIM PE"},
    {69120, 240, "IAD US"}, {69360, 240, "RDU US"}, {69600, 240, "PTY PA"},
    {69840, 240, "YTZ CA"}, {70080, 240, "YYZ CA"}, {70320, 240, "FLL US"},
    {70560, 240, "PIT US"}, {70800, 240, "MIA US"}, {71040, 240, "CLT US"},
    {71280, 240, "MCO US"}, {71520, 240, "RSW US"}, {71760, 240, "CLE US"},
    {72000, 240, "HAV CU"}, {72240, 240, "TPA US"}, {72480, 240, "CMH US"},
    {72720, 240, "DTW US"}, {72960, 240, "SJO CR"}, {73200, 240, "ATL US"},
    {73440, 240, "CVG US"}, {73680, 240, "IND US"}, {73920, 240, "BNA US"},
    {74160, 240, "CUN MX"}, {74400, 240, "MDW US"}, {74640, 240, "ORD US"},
    {74640, 240, "MKE US"}, {75120, 240, "MEM US"}, {75360, 240, "MSY US"},
    {75600, 240, "STL US"}, {75840, 240, "MSP US"}, {76080, 240, "MCI US"},
    {76320, 240, "HOU US"}, {76560, 240, "IAH US"}, {76800, 240, "DAL US"},
    {77040, 240, "DFW US"}, {77280, 240, "YWG CA"}, {77520, 240, "AUS US"},
    {77760, 240, "SAT US"}, {78000, 240, "NLU MX"}, {78240, 240, "MEX MX"},
    {78480, 240, "MTY MX"}, {78720, 240, "GDL MX"}, {78960, 240, "DEN US"},
    {79200, 240, "PVR MX"}, {79440, 240, "IPC CL"}, {79680, 240, "SJD MX"},
    {79920, 240, "SLC US"}, {80160, 240, "PHX US"}, {80400, 240, "YEG CA"},
    {80640, 240, "YYC CA"}, {80880, 240, "LAS US"}, {81120, 240, "TIJ MX"},
    {81360, 240, "SAN US"}, {81600, 240, "ONT US"}, {81840, 240, "SNA US"},
    {82080, 240, "BUR US"}, {82320, 240, "LAX US"}, {82560, 240, "SMF US"},
    {82800, 240, "SJC US"}, {83040, 240, "OAK US"}, {83280, 240, "SEA US"},
    {83520, 240, "SFO US"}, {83760, 240, "PDX US"}, {84000, 240, "YVR CA"},
    {84240, 240, "PPT PF"}, {84480, 240, "ANC US"}, {84720, 240, "RFF PF"},
    {84960, 240, "BOB PF"}, {85200, 240, "KOA US"}, {85440, 240, "OGG US"},
    {85680, 240, "HNL US"}, {85920, 240, "LIH US"}, {86160, 240, "RAR CK"},
};
