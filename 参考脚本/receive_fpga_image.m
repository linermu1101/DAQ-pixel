% FPGA双14位像素图像接收与处理系统
% 功能：解析FPGA发送的帧数据，提取pixelA和pixelB并分析，使用14位最大值16383进行归一化
clear all; close all; clc;

%% 1. 参数配置（与FPGA严格匹配）
% 网络参数
fpgaIP = '192.168.10.16';   % FPGA设备IP地址
fpgaPort = 24;              % 通信端口
timeout = 30;               % 超时时间(秒)

% 图像参数
frameHeight = 128;          % 行数
frameWidth = 576;            % 列数
headerSize = 4;             % 帧头大小（字节）
pixelSize = 4;              % 每个像素单元占用字节数
totalPixels = frameHeight * frameWidth;  % 总像素单元数
frameSize = headerSize + totalPixels * pixelSize;  % 总帧大小

% 双14位像素配置（核心修正：使用14位最大值进行归一化）
pixelA_Bits = 14;                  
pixelB_Bits = 14;                  
maxPixelVal = 2^14 - 1;     % 修正：14位像素最大值为16383，而非图像尺寸相关值
% 统一使用uint16类型确保位运算兼容性
validPixelMask = uint16(bitshift(1, 14) - 1);  % 14位掩码（0x3FFF）
mask_3F = uint8(hex2dec('3F'));   % 0x3F掩码（提取低6位），与字节类型匹配（uint8）

fixedExpectedVal = uint16(hex2dec('1388'));  % 0x1388 → 十进制5000，uint16类型

% 帧头特征
HEADER_BYTE0 = uint8(hex2dec('33'));  % 统一为uint8类型
HEADER_BYTE1 = uint8(hex2dec('CC'));
HEADER_BYTE3 = uint8(hex2dec('69'));
FRAME_PATTERN_THRESHOLD = 0.8;     
perfectRatio = 1.0;                
ratioTolerance = 1e-6;             

% 显示配置信息
fprintf('===== FPGA双14位像素接收系统 =====\n');
fprintf('图像尺寸: %d行 × %d列（总像素单元: %d）\n', frameHeight, frameWidth, totalPixels);
fprintf('帧结构: %d字节帧头 + %d字节像素数据 → 总大小: %d字节\n', ...
    headerSize, totalPixels*pixelSize, frameSize);
fprintf('连接目标: %s:%d\n', fpgaIP, fpgaPort);
fprintf('14位像素最大值: %d (0x%X)\n', maxPixelVal, maxPixelVal);  % 显示14位最大值
fprintf('像素验证预期值: 0x%X（十进制%d，uint16类型）\n', fixedExpectedVal, fixedExpectedVal);

%% 2. 从FPGA接收数据
try
    % 创建socket连接
    sock = java.net.Socket();
    sock.setSoTimeout(timeout * 1000);
    addr = java.net.InetAddress.getByName(fpgaIP);
    
    % 验证IPv4地址
    if ~isa(addr, 'java.net.Inet4Address')
        error('仅支持IPv4地址连接');
    end
    
    % 建立连接
    sock.connect(java.net.InetSocketAddress(addr, fpgaPort), timeout * 1000);
    fprintf('成功连接到FPGA，等待数据传输...\n');
    
    % 接收数据
    inStream = sock.getInputStream();
    dataStream = java.io.DataInputStream(inStream);
    data = uint8([]);
    startTime = tic();
    maxReceiveBytes = frameSize * 3;  % 最多接收N帧数据
    
    while length(data) < maxReceiveBytes && toc(startTime) < timeout
        if dataStream.available() > 0
            byteVal = dataStream.read();
            if byteVal == -1  % 连接关闭
                break;
            end
            data = [data, uint8(byteVal)];
            
            % 每接收50000字节显示进度
            if mod(length(data), 50000) == 0
                fprintf('\r已接收: %d字节 (%.1f%%)', ...
                    length(data), length(data)/maxReceiveBytes*100);
            end
        else
            pause(0.001);  % 降低CPU占用
        end
    end
    
    % 关闭连接
    sock.close();
    fprintf('\n连接已关闭，共接收 %d 字节数据\n', length(data));
    
    % 保存原始数据
    save('received_raw_data.mat', 'data');
    fprintf('原始数据已保存到 received_raw_data.mat\n');
    
    % 验证数据量是否足够
    if length(data) < frameSize
        error('接收数据不足，至少需要%d字节（1帧）', frameSize);
    end
    
catch ME
    fprintf('\n接收失败: %s\n', ME.message);
    if exist('sock', 'var') && ~sock.isClosed()
        sock.close();
    end
    return;
end

%% 3. 帧头检测与完整帧提取
fprintf('\n===== 帧头检测与完整帧提取 =====\n');
dataLen = length(data);
validHeaders = [];
frameIDList = [];  % 存储提取的2位帧ID

% 1. 检测所有有效的帧头
for i = 1:(dataLen - frameSize + 1)
    if i + 3 > dataLen
        break;
    end
    h0 = data(i);       % 第1字节（0x33）
    h1 = data(i+1);     % 第2字节（0xCC）
    h2 = data(i+2);     % 第3字节
    h3 = data(i+3);     % 第4字节（0x69）
    
    % 帧头验证（所有操作数均为uint8类型）
    if h0 == HEADER_BYTE0 && h1 == HEADER_BYTE1 && h3 == HEADER_BYTE3 && ...
       (i + frameSize - 1 <= dataLen)
        validHeaders = [validHeaders, i];
        frameID = uint8(bitand(h2, uint8(3)));  % 确保类型匹配（都是uint8）
        frameIDList = [frameIDList, frameID];
        fprintf('有效帧头 @ 位置 %d (frame id: %d) → 可提取完整帧\n', ...
            i, frameID);
    end
end

% 2. 处理无有效帧头的极端情况
if isempty(validHeaders)
    fprintf('警告：未检测到可构成完整帧的帧头，尝试手动备选位置...\n');
    manualCandidates = [1, frameSize+1, 2*frameSize+1];
    for pos = manualCandidates
        if pos + frameSize - 1 <= dataLen && pos > 0 && pos + 3 <= dataLen
            h2 = data(pos+2);
            frameID = uint8(bitand(h2, uint8(3)));  % 类型匹配
            validHeaders = [validHeaders, pos];
            frameIDList = [frameIDList, frameID];
            fprintf('手动备选帧头 @ 位置 %d (frame id: %d) → 可提取完整帧\n', pos, frameID);
        end
    end
end

% 3. 确保至少有一个有效帧头
if isempty(validHeaders)
    error('无法找到可提取完整帧的有效帧头，请检查数据完整性');
end

%% 4. 提取所有有效帧并计算有效占比
numValidFrames = length(validHeaders);
frameDataList = cell(numValidFrames, 1);
validRatioA_List = zeros(numValidFrames, 1);
validRatioB_List = zeros(numValidFrames, 1);
validRatioAvg_List = zeros(numValidFrames, 1);

fprintf('\n===== 计算所有有效帧的有效占比 =====\n');
for idx = 1:numValidFrames
    % 提取当前帧数据
    pos = validHeaders(idx);
    frameID = frameIDList(idx);
    frameData = data(pos : pos + frameSize - 1);
    frameDataList{idx} = frameData;
    
    % 提取像素数据（跳过帧头）
    pixelData = frameData(headerSize+1:end);
    
    % 计算双像素有效占比
    validCountA = 0;
    validCountB = 0;
    for pixelIdx = 1:totalPixels
        byteStart = (pixelIdx - 1) * pixelSize + 1;
        byteEnd = byteStart + 3;
        if byteEnd > length(pixelData)
            continue;
        end
        
        % 提取4字节（均为uint8类型）
        b0 = uint8(pixelData(byteStart));     % 字节0：pixelA高6位
        b1 = uint8(pixelData(byteStart + 1)); % 字节1：pixelA低8位
        b2 = uint8(pixelData(byteStart + 2)); % 字节2：pixelB高6位
        b3 = uint8(pixelData(byteStart + 3)); % 字节3：pixelB低8位
        
        % 解析pixelA（14位）：bitand操作数均为uint8类型
        pixelA_high6 = bitand(b0, mask_3F);  % b0和mask_3F都是uint8
        pixelA = bitshift(uint16(pixelA_high6), 8) + uint16(b1);  % 转为uint16拼接
        pixelA = bitand(pixelA, validPixelMask);  % 都是uint16类型
        
        % 解析pixelB（14位）：bitand操作数均为uint8类型
        pixelB_high6 = bitand(b2, mask_3F);  % b2和mask_3F都是uint8
        pixelB = bitshift(uint16(pixelB_high6), 8) + uint16(b3);  % 转为uint16拼接
        pixelB = bitand(pixelB, validPixelMask);  % 都是uint16类型
        
       
        if pixelA == fixedExpectedVal
            validCountA = validCountA + 1;
        end
        if pixelB == fixedExpectedVal
            validCountB = validCountB + 1;
        end
    end
    
    % 计算并存储有效占比
    validRatioA = validCountA / totalPixels;
    validRatioB = validCountB / totalPixels;
    validRatioAvg = (validRatioA + validRatioB) / 2;
    
    validRatioA_List(idx) = validRatioA;
    validRatioB_List(idx) = validRatioB;
    validRatioAvg_List(idx) = validRatioAvg;
    
    fprintf('帧ID: %d → A有效: %.4f, B有效: %.4f, 平均: %.4f\n', ...
        frameID, validRatioA, validRatioB, validRatioAvg);
end

%% 5. 选择最优帧（优先完美帧）
perfectFrameIndices = find(...
    abs(validRatioA_List - perfectRatio) < ratioTolerance & ...
    abs(validRatioB_List - perfectRatio) < ratioTolerance ...
);
selectedIdx = [];

if ~isempty(perfectFrameIndices)
    selectedIdx = perfectFrameIndices(1);
    selectedFrameID = frameIDList(selectedIdx);
    fprintf('\n========================================\n');
    fprintf('检测到双通道均为100%%的完美帧！\n');
    fprintf('优先选择该帧进行分析，帧ID: %d（共检测到%d个完美帧）\n', ...
        selectedFrameID, length(perfectFrameIndices));
    fprintf('========================================\n');
else
    [maxRatio, selectedIdx] = max(validRatioAvg_List);
    selectedFrameID = frameIDList(selectedIdx);
    fprintf('\n未检测到完美帧，选择平均有效占比最大的帧（ID: %d, 平均占比: %.4f）\n', ...
        selectedFrameID, maxRatio);
end

% 确认选择的帧完整性
selectedPos = validHeaders(selectedIdx);
frameData = frameDataList{selectedIdx};
selectedRatioA = validRatioA_List(selectedIdx);
selectedRatioB = validRatioB_List(selectedIdx);

if length(frameData) ~= frameSize
    error('选择的帧数据不完整（实际%d字节，预期%d字节）', length(frameData), frameSize);
else
    fprintf('\n最终选择的帧：\n');
    fprintf('帧头位置：%d，帧ID：%d\n', selectedPos, selectedFrameID);
    fprintf('pixelA有效占比：%.4f，pixelB有效占比：%.4f\n', ...
        selectedRatioA, selectedRatioB);
end

%% 6. 所选帧数据解析与验证
fprintf('\n===== 所选帧数据解析与验证 =====\n');

% 提取帧头和像素数据
header = frameData(1:headerSize);
pixelData = frameData(headerSize+1:end);

% 解析帧头信息
fprintf('帧头解析: 0x%02X 0x%02X 0x%02X 0x%02X\n', header(1), header(2), header(3), header(4));
parsedFrameID = uint8(bitand(header(3), uint8(3)));  % 类型匹配
fprintf('解析帧ID: %d（与选择的帧ID一致）\n', parsedFrameID);

% 解析双像素矩阵并验证
pixelAValues = zeros(frameHeight, frameWidth, 'uint16');
pixelBValues = zeros(frameHeight, frameWidth, 'uint16');
% 存储异常像素的原始4字节数据
abnormalRawDataA = cell(frameHeight, frameWidth);  % [row][col] = [b0,b1,b2,b3]
validCountA = 0;
validCountB = 0;

for row = 1:frameHeight
    for col = 1:frameWidth
        pixelIdx = (row - 1) * frameWidth + (col - 1) + 1;
        byteStart = (pixelIdx - 1) * pixelSize + 1;
        byteEnd = byteStart + 3;
        if byteEnd > length(pixelData)
            pixelAValues(row, col) = uint16(0);
            pixelBValues(row, col) = uint16(0);
            continue;
        end
        
        % 提取4字节（uint8类型）并保存原始数据
        b0 = uint8(pixelData(byteStart));
        b1 = uint8(pixelData(byteStart + 1));
        b2 = uint8(pixelData(byteStart + 2));
        b3 = uint8(pixelData(byteStart + 3));
        
        % 解析pixelA（类型严格匹配）
        pixelA_high6 = bitand(b0, mask_3F);  % 都是uint8
        pixelA = bitshift(uint16(pixelA_high6), 8) + uint16(b1);
        pixelA = bitand(pixelA, validPixelMask);  % 都是uint16
        pixelAValues(row, col) = pixelA;
        
        % 解析pixelB（类型严格匹配）
        pixelB_high6 = bitand(b2, mask_3F);  % 都是uint8
        pixelB = bitshift(uint16(pixelB_high6), 8) + uint16(b3);
        pixelB = bitand(pixelB, validPixelMask);  % 都是uint16
        pixelBValues(row, col) = pixelB;
        
      
        if pixelA == fixedExpectedVal
            validCountA = validCountA + 1;
        else
            abnormalRawDataA{row, col} = [b0, b1, b2, b3];  % 保存异常像素的原始字节
        end
        if pixelB == fixedExpectedVal
            validCountB = validCountB + 1;
        end
    end
end

% 验证结果
validRatioA = validCountA / totalPixels;
validRatioB = validCountB / totalPixels;

if abs(validRatioA - perfectRatio) < ratioTolerance && ...
   abs(validRatioB - perfectRatio) < ratioTolerance
    fprintf('所选帧验证通过：完美帧（双通道100%%符合预期值0x%X）\n', fixedExpectedVal); 
else
    fprintf('所选帧验证结果：\n');
    fprintf('  pixelA符合预期值0x%X比例: %.4f（%d/%d）\n', ...
        fixedExpectedVal, validRatioA, validCountA, totalPixels);  
    fprintf('  pixelB符合预期值0x%X比例: %.4f（%d/%d）\n', ...
        fixedExpectedVal, validRatioB, validCountB, totalPixels);  
end

% 调试信息
fprintf('\n像素解析调试（前8行第一列）:\n');
for row = 1:8
    col = 1;
    fprintf('行%d,列%d: 预期=0x%X（十进制%d）\n', row-1, col-1, fixedExpectedVal, fixedExpectedVal);
    pa = pixelAValues(row, col);
    pb = pixelBValues(row, col);
    
    if pa == fixedExpectedVal
        pa_result = '符合';
    else
        pa_result = '不符';
    end
    
    if pb == fixedExpectedVal
        pb_result = '符合';
    else
        pb_result = '不符';
    end
    
    fprintf('  pixelA: 实际=0x%X → %s\n', pa, pa_result);
    fprintf('  pixelB: 实际=0x%X → %s\n', pb, pb_result);
end

%% 7. 异常行检测与分析
fprintf('\n===== 异常行检测与分析 =====\n');

% 初始化异常检测变量
abnormalRowsA = 0;
abnormalRowsB = 0;
isAbnormalA = false(frameHeight, 1);
isAbnormalB = false(frameHeight, 1);
abnormalPixelInfoA = cell(frameHeight, 1);
abnormalPixelInfoB = cell(frameHeight, 1);

% 非完美帧时执行详细检测
if ~(abs(validRatioA - perfectRatio) < ratioTolerance && ...
     abs(validRatioB - perfectRatio) < ratioTolerance)
    % 逐行检测pixelA
    for row = 1:frameHeight
        rowIdx0 = row - 1;
        abnormalCount = 0;
        cols = [];
        actualVals = [];
        expectedVals = [];
        
        for col = 1:frameWidth
            colIdx0 = col - 1;
            actualVal = pixelAValues(row, col);
            
            if actualVal ~= fixedExpectedVal
                abnormalCount = abnormalCount + 1;
                cols = [cols, colIdx0];
                actualVals = [actualVals, actualVal];
                expectedVals = [expectedVals, fixedExpectedVal];  % 存储固定预期值
            end
        end
        
        if abnormalCount > 0
            abnormalRowsA = abnormalRowsA + 1;
            isAbnormalA(row) = true;
            abnormalPixelInfoA{row} = [cols; actualVals; expectedVals];
        end
    end
    
    % 逐行检测pixelB
    for row = 1:frameHeight
        rowIdx0 = row - 1;
        abnormalCount = 0;
        cols = [];
        actualVals = [];
        expectedVals = [];
        
        for col = 1:frameWidth
            colIdx0 = col - 1;
            actualVal = pixelBValues(row, col);
            
            if actualVal ~= fixedExpectedVal
                abnormalCount = abnormalCount + 1;
                cols = [cols, colIdx0];
                actualVals = [actualVals, actualVal];
                expectedVals = [expectedVals, fixedExpectedVal];  % 存储固定预期值
            end
        end
        
        if abnormalCount > 0
            abnormalRowsB = abnormalRowsB + 1;
            isAbnormalB(row) = true;
            abnormalPixelInfoB{row} = [cols; actualVals; expectedVals];
        end
    end
    
    % 显示检测结果
    fprintf('异常检测结果:\n');
    fprintf('  pixelA: 共%d行，%d行存在异常像素\n', frameHeight, abnormalRowsA);
    fprintf('  pixelB: 共%d行，%d行存在异常像素\n', frameHeight, abnormalRowsB);
    
    % 显示pixelA异常详情
    if abnormalRowsA > 0
        fprintf('\n----- pixelA异常行详情（含原始数据）-----\n');
        for row = 1:frameHeight
            if isAbnormalA(row)
                rowIdx0 = row - 1;
                info = abnormalPixelInfoA{row};
                cols = info(1, :);
                actuals = info(2, :);
                expecteds = info(3, :);
                
                fprintf('行%d（0-based）: 异常像素数=%d\n', rowIdx0, length(cols));
                fprintf('  列位置: %s\n', mat2str(cols));
                fprintf('  实际值: %s\n', strjoin(cellfun(@(x) sprintf('0x%X', x), num2cell(actuals), 'UniformOutput', false), ', '));
                fprintf('  预期值: %s\n', strjoin(cellfun(@(x) sprintf('0x%X', x), num2cell(expecteds), 'UniformOutput', false), ', '));
                % 显示该异常行中所有异常像素的原始4字节数据
                fprintf('  原始字节数据:\n');
                for c = 1:length(cols)
                    col = cols(c) + 1;  % 转换为1-based索引
                    raw = abnormalRawDataA{row, col};  % 获取原始字节
                    fprintf('    列%d: 0x%02X 0x%02X 0x%02X 0x%02X\n', ...
                        cols(c), raw(1), raw(2), raw(3), raw(4));
                end
            end
        end
    end
    
    % 显示pixelB异常详情
    if abnormalRowsB > 0
        fprintf('\n----- pixelB异常行详情 -----\n');
        for row = 1:frameHeight
            if isAbnormalB(row)
                rowIdx0 = row - 1;
                info = abnormalPixelInfoB{row};
                cols = info(1, :);
                actuals = info(2, :);
                expecteds = info(3, :);
                
                fprintf('行%d（0-based）: 异常像素数=%d\n', rowIdx0, length(cols));
                fprintf('  列位置: %s\n', mat2str(cols));
                fprintf('  实际值: %s\n', strjoin(cellfun(@(x) sprintf('0x%X', x), num2cell(actuals), 'UniformOutput', false), ', '));
                fprintf('  预期值: %s\n', strjoin(cellfun(@(x) sprintf('0x%X', x), num2cell(expecteds), 'UniformOutput', false), ', '));
            end
        end
    end
else
    fprintf('所选帧为完美帧，双通道均无异常像素（所有像素均等于预期值0x%X）\n', fixedExpectedVal); 
end

%% 8. 图像显示与结果保存（使用14位最大值进行归一化）
figure('Name', 'FPGA双14位像素分析结果', 'Position', [100, 100, 1200, 800]);

% 显示pixelA图像（使用14位最大值归一化）
subplot(2, 2, 1);
normalizedA = mat2gray(pixelAValues, [0, double(maxPixelVal)]);  % 使用14位最大值16383
imshow(normalizedA);
colormap(gca, flip(gray));  % 反转灰度colormap：数值大→颜色深
title(sprintf('pixelA图像（frame id: %d）\n有效占比: %.4f（预期值0x%X）\n（数值越大，颜色越深）', ...
    selectedFrameID, validRatioA, fixedExpectedVal)); 
colorbar;
axis on; axis image;

% 显示pixelA异常热力图
subplot(2, 2, 2);
if abs(validRatioA - perfectRatio) < ratioTolerance
    heatmapA = zeros(frameHeight, frameWidth);
    imshow(heatmapA, [0, 1]);
    title(sprintf('pixelA无异常像素（预期值0x%X）', fixedExpectedVal)); 
else
    heatmapA = zeros(frameHeight, frameWidth);
    for row = 1:frameHeight
        if isAbnormalA(row)
            cols = abnormalPixelInfoA{row}(1, :);
            heatmapA(row, cols + 1) = 1;
        end
    end
    imshow(heatmapA, [0, 1]);
    title(sprintf('pixelA异常像素分布（红色为异常，预期值0x%X）', fixedExpectedVal)); 
end
colormap(gca, jet);
colorbar;
axis on; axis image;

% 显示pixelB图像（使用14位最大值归一化）
subplot(2, 2, 3);
normalizedB = mat2gray(pixelBValues, [0, double(maxPixelVal)]);  % 使用14位最大值16383
imshow(normalizedB);
colormap(gca, flip(gray));  % 反转灰度colormap：数值大→颜色深
title(sprintf('pixelB图像（frame id: %d）\n有效占比: %.4f（预期值0x%X）\n（数值越大，颜色越深）', ...
    selectedFrameID, validRatioB, fixedExpectedVal)); 
colorbar;
axis on; axis image;

% 显示pixelB异常热力图
subplot(2, 2, 4);
if abs(validRatioB - perfectRatio) < ratioTolerance
    heatmapB = zeros(frameHeight, frameWidth);
    imshow(heatmapB, [0, 1]);
    title(sprintf('pixelB无异常像素（预期值0x%X）', fixedExpectedVal));  
else
    heatmapB = zeros(frameHeight, frameWidth);
    for row = 1:frameHeight
        if isAbnormalB(row)
            cols = abnormalPixelInfoB{row}(1, :);
            heatmapB(row, cols + 1) = 1;
        end
    end
    imshow(heatmapB, [0, 1]);
    title(sprintf('pixelB异常像素分布（红色为异常，预期值0x%X）', fixedExpectedVal)); 
end
colormap(gca, jet);
colorbar;
axis on; axis image;

% 保存所有分析结果
save('fpga_double_pixel_result.mat', ...
    'pixelAValues', 'pixelBValues', 'frameData', 'selectedFrameID', ...
    'validRatioA', 'validRatioB', 'isAbnormalA', 'isAbnormalB', ...
    'abnormalPixelInfoA', 'abnormalPixelInfoB', 'abnormalRawDataA', ...
    'fixedExpectedVal', 'maxPixelVal');  % 保存14位最大值参数
fprintf('\n所有分析结果已保存到 fpga_double_pixel_result.mat\n');

%% 9. 异常行数据提取（可选）
fprintf('\n===== 异常行数据提取 =====\n');
if abs(validRatioA - perfectRatio) < ratioTolerance && ...
   abs(validRatioB - perfectRatio) < ratioTolerance
    fprintf('所选帧为完美帧（所有像素均等于预期值0x%X），无需提取异常行数据\n', fixedExpectedVal);
else
    % 提取pixelA异常行原始数据
    if abnormalRowsA > 0
        abnormalRowsA_Idx = find(isAbnormalA);
        abnormalA_RawData = cell(length(abnormalRowsA_Idx), 1);
        for i = 1:length(abnormalRowsA_Idx)
            row = abnormalRowsA_Idx(i);
            byteStart = headerSize + 1 + (row - 1) * frameWidth * pixelSize;
            byteEnd = byteStart + frameWidth * pixelSize - 1;
            abnormalA_RawData{i} = frameData(byteStart:byteEnd);
        end
        save('fpga_abnormalA_data.mat', 'abnormalRowsA_Idx', 'abnormalA_RawData', 'fixedExpectedVal', 'maxPixelVal');
        fprintf('pixelA异常行原始数据已保存到 fpga_abnormalA_data.mat\n');
    end
    
    % 提取pixelB异常行索引
    if abnormalRowsB > 0
        abnormalRowsB_Idx = find(isAbnormalB);
        save('fpga_abnormalB_indices.mat', 'abnormalRowsB_Idx', 'fixedExpectedVal', 'maxPixelVal');
        fprintf('pixelB异常行索引已保存到 fpga_abnormalB_indices.mat\n');
    end
end
